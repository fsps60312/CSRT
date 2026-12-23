#version 430
// NOTE: Shader::InjectComputeShaderCode() (common/shader.cpp) automatically inserts
// `layout(local_size_x = WORK_GROUP_SIZE_X, local_size_y = WORK_GROUP_SIZE_Y) in;`
// immediately after line 1 (`#version 430`), so line 1 must remain `#version 430`.

// Output render target: one invocation of main() writes one pixel to this RGBA16F image,
// which is later drawn onto a fullscreen quad by MyTextureFragmentShader.glsl.
layout(rgba16f, binding = 0) uniform image2D img_output;

// ============================================================================
// Scene Data Structures (packed in std430 layout by GPU::Padded in common/gpu.cpp)
// ============================================================================

// Hot traversal-only triangle geometry is packed tightly as 9 floats (36 bytes) per triangle:
//   [v0.x, v0.y, v0.z, e1.x, e1.y, e1.z, e2.x, e2.y, e2.z]
// Cold shading-only triangle attributes (32 bytes, fetched once per shaded hit).
struct TriangleAttr {
	vec2 uv0;
	vec2 uv1;
	vec2 uv2;
	int material_id;
	int _pad;
};
struct Material{
	vec3 ambient;          // Ambient RGB color (used when untextured)
	vec3 diffuse;          // Diffuse RGB color (used when untextured)
	vec3 specular;         // Specular highlight RGB color
	float specular_exp;    // Blinn-Phong shininess exponent
	ivec3 diffuse_texture; // (width, height, start_offset in buf_texture[]); z == -1 means untextured
	float alpha;           // Opacity in [0, 1]: 1 = opaque, < 1 = translucent
};

// Compact 64-byte SoA 4-wide BVH node with conservative FP16 child AABBs
// (matches BVH4NodeData in common/bvh_node.hpp: ONE exact 64-byte L3 cache line!).
// Bounds packing (each uint packs 2 half-floats via packHalf2x16):
//   bx = (min_x[0..1], min_x[2..3], max_x[0..1], max_x[2..3])
//   by = (min_y[0..1], min_y[2..3], max_y[0..1], max_y[2..3])
//   bz = (min_z[0..1], min_z[2..3], max_z[0..1], max_z[2..3])
// Child encoding:
//   child[i] == 0 : empty slot (root is index 0, never referenced as a child)
//   child[i] >  0 : internal BVH4 node index
//   child[i] <  0 : leaf encoded as ~((count << 24) | first_tri)
struct BVH4Node {
	uvec4 bx;
	uvec4 by;
	uvec4 bz;
	ivec4 child;
};

// Shader Storage Buffer Objects (SSBOs) uploaded from the CPU each frame (except textures,
// which are only re-uploaded when new textures are lazily loaded):
layout(std430,  binding = 0) readonly buffer triangle_geom { float        buf_tri_geom[]; };         // Tightly packed 36B (9 floats/tri) in BVH leaf order
layout(std430,  binding = 1) readonly buffer materials     { Material     buf_material[]; };         // Material table
layout(std430,  binding = 2) readonly buffer textures      { vec4         buf_texture[];  };         // Flattened RGBA pixels of all loaded textures
layout(std430,  binding = 3) readonly buffer lights        { int light_count; vec4 buf_light[]; };   // Point lights: xyz = world pos, w = intensity/power
layout(std430,  binding = 4) readonly buffer bvh_nodes     { BVH4Node     buf_bvh[];      };         // Compact 64-byte FP16 SoA BVH4 nodes (index 0 = root)
layout(std430,  binding = 5) readonly buffer triangle_attr { TriangleAttr buf_tri_attr[]; };         // Cold shading attributes (uv0..uv2, material_id)

const float PI    = acos(-1);
// Largest representable 32-bit float; used as "no intersection / infinity".
// https://stackoverflow.com/questions/16069959/glsl-how-to-ensure-largest-possible-float-value-without-overflow
const float FLT_MAX=3.402823466e+38f;

// ============================================================================
// Per-Frame Uniforms (sent by GPU::SendUniforms in common/gpu.cpp)
// ============================================================================

uniform int tri_num;

uniform vec3  eye;                 // Camera world position
uniform vec3  view;                // Normalized camera forward direction
uniform vec3  up;                  // Camera up vector
uniform float fov;                 // Horizontal field of view (radians)
uniform uint initial_random_seed;  // Per-frame random seed (for stochastic effects / path tracing)

// Ray state carried through traversal and shading.
struct Ray {
	int   pre_obj, obj;  // pre_obj: triangle hit in previous step (ignored to avoid self-hit); obj: current closest hit (-1 = miss)
	float t, i;          // t: closest hit distance along dir; i: remaining ray intensity/transmittance for alpha blending
	vec3  pos, dir, n;   // pos: ray origin (updated to hit point after Intersect); dir: unit direction; n: surface normal at hit
	vec2  uv;            // Barycentric coordinates (s1, s2) of the hit on the triangle (weight of v0 is 1 - s1 - s2)
};

// ============================================================================
// Pseudo-Random Number Generator (currently ready for stochastic/Monte Carlo sampling)
// ============================================================================

uint random_seed;
uint random() {
	random_seed*=0xdefaced;
	random_seed+=0x20190918;
	random_seed+=random_seed>>20;
	return random_seed;
}
// Converts 23 random bits into an IEEE-754 float in [1.0, 2.0), then subtracts 1.0 -> [0.0, 1.0).
// https://stackoverflow.com/questions/4200224/random-noise-functions-for-glsl
float random_float(){
	const uint ieee_mantissa=0x007FFFFFu;
	const uint ieee_one    =0x3F800000u;
	uint r=random();
	r&=ieee_mantissa;
	r|=ieee_one;
	float f=uintBitsToFloat(r);
	return f-1.0f;
}

// ============================================================================
// Ray-Triangle & Ray-AABB Intersection Primitives
// ============================================================================

// Moller-Trumbore ray-triangle intersection with backface culling.
// Solves: r.pos + t * r.dir = v0 + s1 * e1 + s2 * e2 (edges e1/e2 precomputed on CPU)
// Updates r.obj, r.t, and r.uv if a closer valid hit (0 < t < r.t) is found.
void TriangleIntersect(inout Ray r, in int obj_id) {
	// Skip the triangle we just passed through (prevents self-intersection on translucent surfaces)
	if (obj_id == r.pre_obj) return;
	const int base = obj_id * 9;

	// Fetch edges e1, e2 first so backfacing triangles reject before reading v0
	const vec3 e1 = vec3(buf_tri_geom[base + 3], buf_tri_geom[base + 4], buf_tri_geom[base + 5]);
	const vec3 e2 = vec3(buf_tri_geom[base + 6], buf_tri_geom[base + 7], buf_tri_geom[base + 8]);

	// det = dot(e1, cross(r.dir, e2)) == dot(cross(e1, e2), -r.dir)
	// Positive det means the ray hits the front face; <= 0 means backface or parallel ray.
	const vec3 pvec = cross(r.dir, e2);
	const float det = dot(e1, pvec);
	if (det <= 1e-8f) return;

	const float inv_det = 1.0f / det;
	const vec3 v0 = vec3(buf_tri_geom[base + 0], buf_tri_geom[base + 1], buf_tri_geom[base + 2]);
	const vec3 o = r.pos - v0;

	// First barycentric coordinate s1 (weight of vertex v1); must lie in [0, 1]
	const float s1 = dot(o, pvec) * inv_det;
	if (s1 < 0.0f || s1 > 1.0f) return;

	// Second barycentric coordinate s2 (weight of vertex v2); requires s2 >= 0 and s1 + s2 <= 1
	const vec3 qvec = cross(o, e1);
	const float s2 = dot(r.dir, qvec) * inv_det;
	if (s2 < 0.0f || s1 + s2 > 1.0f) return;

	// Distance t along the ray; keep hit only if in front of origin and closer than current r.t
	const float t = dot(e2, qvec) * inv_det;
	if (t > 0.0f && t < r.t) {
		r.obj = obj_id;
		r.t   = t;
		r.uv  = vec2(s1, s2);
	}
}

// Precomputes 1.0 / dir while clamping near-zero components to avoid 0 * Inf = NaN in AABBIntersect.
vec3 SafeInvDir(in vec3 dir) {
	return vec3(
		abs(dir.x) < 1e-12f ? (dir.x >= 0.0f ? 1e12f : -1e12f) : 1.0f / dir.x,
		abs(dir.y) < 1e-12f ? (dir.y >= 0.0f ? 1e12f : -1e12f) : 1.0f / dir.y,
		abs(dir.z) < 1e-12f ? (dir.z >= 0.0f ? 1e12f : -1e12f) : 1.0f / dir.z
	);
}

// ============================================================================
// 4-Wide SoA BVH4 Traversal
// ============================================================================
// Tree layout invariants guaranteed by BVHNode::Build() (common/bvh_node.cpp):
//   - Index 0 is the root BVH4Node (never referenced as a child, so child == 0 is empty).
//   - Negative child values encode leaves: uint u = uint(~child);
//     first_tri = int(u & 0xFFFFFFu), count = int(u >> 24u).
//   - All 4 child AABBs are tested simultaneously using vec4 slab arithmetic;
//     hits are ordered farthest-to-nearest on the stack so the nearest child is
//     descended first and distant subtrees are culled on pop with `stack_t[sp] < r.t`.

// Transposed Shared Local Memory (SLM) short-stack: 2 KB/workgroup (32 B/pixel),
// staying under Intel Iris Xe's 36 B/pixel budget to preserve ~100% EU occupancy.
// Each thread accesses only its own column `lid` (no barriers needed, bank-conflict-free).
// Covers ~89% of BVHIntersect pushes (sp < 4) and ~99.7% of HitTest pushes (sp < 8).
shared int  s_stack[4][64];
shared uint s_stack_aux[4][64]; // BVHIntersect: floatBitsToUint(t); HitTest: uint(child) for sp 4..7

#define PUSH_BVH(c, t) \
	do { \
		if (sp < 4) { s_stack[sp][lid] = (c); s_stack_aux[sp][lid] = floatBitsToUint(t); } \
		else { ov_c[sp - 4] = (c); ov_t[sp - 4] = (t); } \
		sp++; \
	} while (false)

// Closest-hit BVH4 traversal: finds the nearest triangle along ray `r`.
// Loads node axes sequentially to minimize live register count on Intel Iris Xe,
// descends the nearest hit directly in `cur` without touching the stack on single-child hits,
// and uses the 2 KB/WG SLM short-stack before overflowing to private memory.
void BVHIntersect(inout Ray r) {
	const vec3 inv_dir = SafeInvDir(r.dir);
	const uint lid = gl_LocalInvocationIndex;
	int   ov_c[20];
	float ov_t[20];
	int   sp = 0;

	int cur = 0;
	while (true) {
		if (cur < 0) {
			// Leaf node: unpack contiguous triangle range
			const uint u = uint(~cur);
			const int first = int(u & 0xFFFFFFu);
			const int end   = first + int(u >> 24u);
			for (int i = first; i < end; i++) {
				TriangleIntersect(r, i);
			}
		} else {
			uvec4 b = buf_bvh[cur].bx;
			vec4 t1 = (vec4(unpackHalf2x16(b.x), unpackHalf2x16(b.y)) - r.pos.x) * inv_dir.x;
			vec4 t2 = (vec4(unpackHalf2x16(b.z), unpackHalf2x16(b.w)) - r.pos.x) * inv_dir.x;
			vec4 tmin = min(t1, t2);
			vec4 tmax = max(t1, t2);

			b = buf_bvh[cur].by;
			t1 = (vec4(unpackHalf2x16(b.x), unpackHalf2x16(b.y)) - r.pos.y) * inv_dir.y;
			t2 = (vec4(unpackHalf2x16(b.z), unpackHalf2x16(b.w)) - r.pos.y) * inv_dir.y;
			tmin = max(tmin, min(t1, t2));
			tmax = min(tmax, max(t1, t2));

			b = buf_bvh[cur].bz;
			t1 = (vec4(unpackHalf2x16(b.x), unpackHalf2x16(b.y)) - r.pos.z) * inv_dir.z;
			t2 = (vec4(unpackHalf2x16(b.z), unpackHalf2x16(b.w)) - r.pos.z) * inv_dir.z;
			tmin = max(tmin, min(t1, t2));
			tmax = min(tmax, max(t1, t2));

			tmin = max(tmin, vec4(0.0f));
			tmax = min(tmax, vec4(r.t));

			const ivec4 ch = buf_bvh[cur].child;

			int   best_c = 0;
			float best_t = FLT_MAX;

			if (ch.x != 0 && tmin.x <= tmax.x) {
				best_c = ch.x;
				best_t = tmin.x;
			}
			if (ch.y != 0 && tmin.y <= tmax.y) {
				if (tmin.y < best_t) {
					if (best_c != 0) { PUSH_BVH(best_c, best_t); }
					best_c = ch.y;
					best_t = tmin.y;
				} else {
					PUSH_BVH(ch.y, tmin.y);
				}
			}
			if (ch.z != 0 && tmin.z <= tmax.z) {
				if (tmin.z < best_t) {
					if (best_c != 0) { PUSH_BVH(best_c, best_t); }
					best_c = ch.z;
					best_t = tmin.z;
				} else {
					PUSH_BVH(ch.z, tmin.z);
				}
			}
			if (ch.w != 0 && tmin.w <= tmax.w) {
				if (tmin.w < best_t) {
					if (best_c != 0) { PUSH_BVH(best_c, best_t); }
					best_c = ch.w;
					best_t = tmin.w;
				} else {
					PUSH_BVH(ch.w, tmin.w);
				}
			}

			if (best_c != 0) {
				cur = best_c;
				continue;
			}
		}

		// Pop next pending node, culling any whose entry distance >= current closest hit r.t
		bool popped = false;
		while (sp > 0) {
			sp--;
			const float st = (sp < 4) ? uintBitsToFloat(s_stack_aux[sp][lid]) : ov_t[sp - 4];
			if (st < r.t) {
				cur = (sp < 4) ? s_stack[sp][lid] : ov_c[sp - 4];
				popped = true;
				break;
			}
		}
		if (!popped) return;
	}
}

#define PUSH_HIT(c) \
	do { \
		if (sp < 4) s_stack[sp][lid] = (c); \
		else if (sp < 8) s_stack_aux[sp - 4][lid] = uint(c); \
		else ov_c[sp - 8] = (c); \
		sp++; \
	} while (false)

// Any-hit BVH4 traversal used for shadow rays: returns true as soon as ANY triangle
// blocks the ray closer than r.t (the distance to the light).
bool HitTest(in Ray r) {
	const vec3 inv_dir = SafeInvDir(r.dir);
	const uint lid = gl_LocalInvocationIndex;
	int ov_c[16];
	int sp = 0;
	const float initial_t = r.t;

	int cur = 0;
	while (true) {
		if (cur < 0) {
			const uint u = uint(~cur);
			const int first = int(u & 0xFFFFFFu);
			const int end   = first + int(u >> 24u);
			for (int i = first; i < end; i++) {
				TriangleIntersect(r, i);
				if (r.t != initial_t) return true; // Occluder found -> early exit
			}
		} else {
			uvec4 b = buf_bvh[cur].bx;
			vec4 t1 = (vec4(unpackHalf2x16(b.x), unpackHalf2x16(b.y)) - r.pos.x) * inv_dir.x;
			vec4 t2 = (vec4(unpackHalf2x16(b.z), unpackHalf2x16(b.w)) - r.pos.x) * inv_dir.x;
			vec4 tmin = min(t1, t2);
			vec4 tmax = max(t1, t2);

			b = buf_bvh[cur].by;
			t1 = (vec4(unpackHalf2x16(b.x), unpackHalf2x16(b.y)) - r.pos.y) * inv_dir.y;
			t2 = (vec4(unpackHalf2x16(b.z), unpackHalf2x16(b.w)) - r.pos.y) * inv_dir.y;
			tmin = max(tmin, min(t1, t2));
			tmax = min(tmax, max(t1, t2));

			b = buf_bvh[cur].bz;
			t1 = (vec4(unpackHalf2x16(b.x), unpackHalf2x16(b.y)) - r.pos.z) * inv_dir.z;
			t2 = (vec4(unpackHalf2x16(b.z), unpackHalf2x16(b.w)) - r.pos.z) * inv_dir.z;
			tmin = max(tmin, min(t1, t2));
			tmax = min(tmax, max(t1, t2));

			tmin = max(tmin, vec4(0.0f));
			tmax = min(tmax, vec4(r.t));

			const ivec4 ch = buf_bvh[cur].child;
			int next = 0;
			if (ch.x != 0 && tmin.x <= tmax.x) { next = ch.x; }
			if (ch.y != 0 && tmin.y <= tmax.y) { if (next != 0) { PUSH_HIT(ch.y); } else next = ch.y; }
			if (ch.z != 0 && tmin.z <= tmax.z) { if (next != 0) { PUSH_HIT(ch.z); } else next = ch.z; }
			if (ch.w != 0 && tmin.w <= tmax.w) { if (next != 0) { PUSH_HIT(ch.w); } else next = ch.w; }

			if (next != 0) {
				cur = next;
				continue;
			}
		}

		if (sp == 0) return false;
		sp--;
		cur = (sp < 4) ? s_stack[sp][lid] : ((sp < 8) ? int(s_stack_aux[sp - 4][lid]) : ov_c[sp - 8]);
	}
}

// Traces ray `r` against the scene; on hit, computes the flat geometric normal
// and moves r.pos forward to the intersection point.
void Intersect(inout Ray r){
	r.t=FLT_MAX;
	r.pre_obj=r.obj; // Remember previous triangle so continuation rays don't re-hit it
	r.obj=-1;
	BVHIntersect(r);
	if(r.obj != -1)
	{
		const int base = r.obj * 9;
		const vec3 e1 = vec3(buf_tri_geom[base + 3], buf_tri_geom[base + 4], buf_tri_geom[base + 5]);
		const vec3 e2 = vec3(buf_tri_geom[base + 6], buf_tri_geom[base + 7], buf_tri_geom[base + 8]);
		r.n = normalize(cross(e1, e2));
		r.pos+=r.dir*r.t;
	}
}

// ============================================================================
// Material, Texture Lookup, and Blinn-Phong Shading
// ============================================================================

// Nearest-neighbor lookup into the flattened buf_texture[] SSBO.
// info = (width, height, base_index).
vec3 GetTextureColor(in ivec3 info,in vec2 uv){
	const int width=info.x,height=info.y,id=info.z;
	const int x=clamp(int(round(uv.x*(width-1))),0,width-1),y=clamp(int(round(uv.y*(height-1))),0,height-1);
	return buf_texture[id+y*width+x].rgb;
}

// Fetches surface shading colors for a triangle hit (using barycentric coords `uv`).
void GetColors(in TriangleAttr attr,in vec2 uv,out vec3 ambient_color,out vec3 diffuse_color,out vec3 specular_color,out float ks_exp){
	const Material mtl=buf_material[attr.material_id];
	specular_color = mtl.specular;
	ks_exp         = mtl.specular_exp;
	if(mtl.diffuse_texture.z==-1){
		// Solid-color material
		ambient_color  = mtl.ambient;
		diffuse_color  = mtl.diffuse;
	}else{
		// Interpolate per-vertex texture UVs using barycentric weights: (1 - s1 - s2)*uv0 + s1*uv1 + s2*uv2
		diffuse_color=GetTextureColor(mtl.diffuse_texture,attr.uv1*uv.x+attr.uv2*uv.y+attr.uv0*(1.0f-uv.x-uv.y));
		ambient_color=diffuse_color*0.5f;
	}
}

// Computes Blinn-Phong direct lighting + hard ray-traced shadows from all point lights.
vec3 PhongLighting(in Ray ray, in TriangleAttr attr){
	vec3 ambient_color,diffuse_color,specular_color;
	float ks_exp;
	GetColors(attr,ray.uv,ambient_color,diffuse_color,specular_color,ks_exp);

	vec3 ret = ambient_color;
	for(int i=0;i<light_count;i++){
		const vec3 light_pos=buf_light[i].xyz;
		const float light_power=buf_light[i].w;

		const vec3 to_light = light_pos - ray.pos;
		// Skip lights behind the surface before computing sqrt/shadow rays;
		// also prevents back-lit specular leaks when dot(n, h) > 0.
		const float n_dot_to_light = dot(ray.n, to_light);
		if (n_dot_to_light <= 0.0f) continue;

		const float dist_sq = dot(to_light, to_light);
		const float dist = sqrt(dist_sq);
		const vec3 light_dir = to_light / dist;

		// Compute Blinn-Phong contribution before tracing the shadow ray so we can
		// skip HitTest entirely when the light's maximum contribution is negligible (< 1%).
		const vec3  h = normalize(-ray.dir + light_dir);
		const float diffuse_factor  = min(n_dot_to_light / dist, 1.0f);
		const float specular_factor = pow(clamp(dot(ray.n, h), 0.0f, 1.0f), ks_exp);
		const float attenuation = light_power / dist_sq;
		const vec3  contrib = (diffuse_color * diffuse_factor + specular_color * specular_factor) * attenuation;
		if (max(contrib.r, max(contrib.g, contrib.b)) < 0.01f) continue;

		// Cast shadow ray from hit point (nudged by 1e-5 along light_dir to avoid self-shadowing)
		// up to distance `dist`.
		Ray ray_light = Ray(-1, ray.obj, dist, 0.0f, ray.pos + 1e-5f * light_dir, light_dir, vec3(0.0f),vec2(0.0f));

		if(!HitTest(ray_light)){
			ret += contrib;
		}
	}
	return ret;
}

// ============================================================================
// Main Ray-Tracing Loop (Front-to-Back Alpha Compositing)
// ============================================================================

// Marches straight through translucent surfaces while remaining transmittance `r.i > 0.1`.
// Opaque surfaces (alpha == 1.0) reduce r.i to 0.0 and stop immediately after 1 hit.
vec3 RayTracing(in Ray r)
{
	vec3 rgb = vec3(0.0f);
	
	while(r.i > 0.1f)
	{
		Intersect(r);
		
		if(r.obj == -1)break; // Ray escaped into background (black)
		const TriangleAttr attr = buf_tri_attr[r.obj];
		const float alpha = buf_material[attr.material_id].alpha;
		rgb += PhongLighting(r, attr) * r.i * alpha;
		r.i *= (1.0f - alpha);
		// Nudge origin slightly past the surface before continuing to the next layer
		r.pos += 1e-5f * r.dir;
	}
	
	return rgb;
}

// ============================================================================
// Compute Shader Entry Point (1 Invocation = 1 Pixel)
// ============================================================================

void main()
{
	// Seed per-pixel PRNG uniquely using frame seed and pixel coordinates
	random_seed=initial_random_seed^(gl_GlobalInvocationID.x)^(1000000007*gl_GlobalInvocationID.y);

	ivec2 pixel_coords = ivec2(gl_GlobalInvocationID.xy);
	ivec2 dims   = imageSize(img_output);
	// Guard against padded workgroups when screen dimensions aren't divisible by workgroup size
	if (pixel_coords.x >= dims.x || pixel_coords.y >= dims.y) return;

	// Build pinhole camera basis on an image plane sized in pixel units:
	//   dx = camera right, dy = camera down, center = middle of the image plane
	//   at distance (dims.x / 2) / tan(fov / 2) in front of `eye`.
	vec3  dx     = normalize(cross(view, up));
	vec3  dy     = normalize(cross(view, dx));
	vec3  center = eye + view * (dims.x / 2.0) / tan(fov / 2.0);
	float x =   pixel_coords.x - dims.x/2.0;
	float y = -(pixel_coords.y - dims.y/2.0); // Flip Y because image y=0 is at the bottom
	
	// Generate primary camera ray through this pixel
	vec3 pos = eye;
	vec3 dir = normalize(center + x * dx + y * dy - eye);
	Ray  ray_start = Ray(-1, -1, FLT_MAX, 1, pos, dir, vec3(0.0f),vec2(0.0f));
	
	// Trace ray and write final RGBA color to output image
	vec4 pixel = vec4(RayTracing(ray_start), 1.0f);
	imageStore(img_output, pixel_coords, pixel);
}
