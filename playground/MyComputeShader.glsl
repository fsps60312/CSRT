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

// Hot traversal-only triangle geometry (48 bytes, precomputed edges e1/e2).
struct TriangleGeom {
	vec3 v0; float _pad0;
	vec3 e1; float _pad1; // v1 - v0
	vec3 e2; float _pad2; // v2 - v0
};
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

// Compact 32-byte BVH node (matches BVHNodeData in common/bvh_node.hpp).
// Sibling pairs (2k, 2k+1) share a single 64-byte GPU cache line.
struct BVHNode {
	vec3 mn;         // AABB min corner
	int  left_first; // internal (count == 0): left child index (right is left_first + 1); leaf (count > 0): first triangle index
	vec3 mx;         // AABB max corner
	int  count;      // 0 = internal node; > 0 = leaf triangle count
};

// Shader Storage Buffer Objects (SSBOs) uploaded from the CPU each frame (except textures,
// which are only re-uploaded when new textures are lazily loaded):
layout(std430,  binding = 0) buffer triangle_geom { TriangleGeom buf_tri_geom[]; };         // Hot geometry (v0, e1, e2) in BVH leaf order
layout(std430,  binding = 1) buffer materials     { Material     buf_material[]; };         // Material table
layout(std430,  binding = 2) buffer textures      { vec4         buf_texture[];  };         // Flattened RGBA pixels of all loaded textures
layout(std430,  binding = 3) buffer lights        { int light_count; vec4 buf_light[]; };   // Point lights: xyz = world pos, w = intensity/power
layout(std430,  binding = 4) buffer bvh_nodes     { BVHNode      buf_bvh[];      };         // Compact 32-byte BVH nodes (index 0 = root)
layout(std430,  binding = 5) buffer triangle_attr { TriangleAttr buf_tri_attr[]; };         // Cold shading attributes (uv0..uv2, material_id)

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
	const TriangleGeom geom = buf_tri_geom[obj_id];

	// det = dot(e1, cross(r.dir, e2)) == dot(cross(e1, e2), -r.dir)
	// Positive det means the ray hits the front face; <= 0 means backface or parallel ray.
	const vec3 pvec = cross(r.dir, geom.e2);
	const float det = dot(geom.e1, pvec);
	if (det <= 1e-8f) return;

	const float inv_det = 1.0f / det;
	const vec3 o = r.pos - geom.v0;

	// First barycentric coordinate s1 (weight of vertex v1); must lie in [0, 1]
	const float s1 = dot(o, pvec) * inv_det;
	if (s1 < 0.0f || s1 > 1.0f) return;

	// Second barycentric coordinate s2 (weight of vertex v2); requires s2 >= 0 and s1 + s2 <= 1
	const vec3 qvec = cross(o, geom.e1);
	const float s2 = dot(r.dir, qvec) * inv_det;
	if (s2 < 0.0f || s1 + s2 > 1.0f) return;

	// Distance t along the ray; keep hit only if in front of origin and closer than current r.t
	const float t = dot(geom.e2, qvec) * inv_det;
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

// Slab-method ray-AABB intersection over the interval [0, max_t].
// Returns the entry distance (>= 0) if the ray hits the box, or FLT_MAX on miss.
float AABBIntersect(in vec3 ray_pos, in vec3 inv_dir, in float max_t, in vec3 aabb_min, in vec3 aabb_max) {
	// Distance to the near/far planes along each axis (x, y, z)
	const vec3 v1 = (aabb_min - ray_pos) * inv_dir;
	const vec3 v2 = (aabb_max - ray_pos) * inv_dir;
	const vec3 mn = min(v1, v2); // Entry t for each axis slab
	const vec3 mx = max(v1, v2); // Exit  t for each axis slab
	// Clamping mn_v >= 0 rejects boxes completely behind the ray;
	// clamping mx_v <= max_t rejects boxes farther than the current closest hit.
	const float mn_v = max(max(mn.x, mn.y), max(mn.z, 0.0f));
	const float mx_v = min(min(mx.x, mx.y), min(mx.z, max_t));
	return mn_v <= mx_v ? mn_v : FLT_MAX;
}

// ============================================================================
// Compact Register-Stack BVH Traversal
// ============================================================================
// Tree layout invariants guaranteed by BVHNode::Build() (common/bvh_node.cpp):
//   - Index 0 is the root node; index 1 is unused padding so every sibling pair
//     (left_first, left_first + 1) starts on a 64-byte cache-line boundary.
//   - Maximum depth is capped at 31, so a fixed 32-entry stack never overflows.
//   - Both children are loaded together from one cache line; the nearer child is
//     descended directly in registers while (far_id, far_t) is pushed so distant
//     subtrees can be culled on pop with `stack_t[sp] < r.t` (zero extra fetches).

// Closest-hit BVH traversal: finds the nearest triangle along ray `r`.
void BVHIntersect(inout Ray r) {
	const vec3 inv_dir = SafeInvDir(r.dir);
	BVHNode node = buf_bvh[0];
	// Early-out for rays that miss the entire scene bounding box (e.g., sky pixels)
	if (AABBIntersect(r.pos, inv_dir, r.t, node.mn, node.mx) == FLT_MAX) return;

	int   stack[32];
	float stack_t[32];
	int   sp = 0;

	while (true) {
		if (node.count > 0) {
			// Leaf node: test all triangles in its contiguous range
			const int end = node.left_first + node.count;
			for (int i = node.left_first; i < end; i++) {
				TriangleIntersect(r, i);
			}
		} else {
			// Fetch both sibling children (adjacent 64-byte cache line)
			const int left_id = node.left_first;
			const BVHNode left_node  = buf_bvh[left_id];
			const BVHNode right_node = buf_bvh[left_id + 1];
			const float tx = AABBIntersect(r.pos, inv_dir, r.t, left_node.mn, left_node.mx);
			const float ty = AABBIntersect(r.pos, inv_dir, r.t, right_node.mn, right_node.mx);

			const bool hit_x = (tx != FLT_MAX);
			const bool hit_y = (ty != FLT_MAX);
			if (hit_x && hit_y) {
				// Descend nearer child in registers; push farther child + entry distance
				if (tx <= ty) {
					stack[sp] = left_id + 1;
					stack_t[sp] = ty;
					sp++;
					node = left_node;
				} else {
					stack[sp] = left_id;
					stack_t[sp] = tx;
					sp++;
					node = right_node;
				}
				continue;
			} else if (hit_x) {
				node = left_node;
				continue;
			} else if (hit_y) {
				node = right_node;
				continue;
			}
		}

		// Pop next pending node, culling any whose entry distance >= current closest hit r.t
		bool popped = false;
		while (sp > 0) {
			sp--;
			if (stack_t[sp] < r.t) {
				node = buf_bvh[stack[sp]];
				popped = true;
				break;
			}
		}
		if (!popped) return;
	}
}

// Any-hit BVH traversal used for shadow rays: returns true as soon as ANY triangle
// blocks the ray closer than r.t (the distance to the light).
bool HitTest(in Ray r) {
	const vec3 inv_dir = SafeInvDir(r.dir);
	BVHNode node = buf_bvh[0];
	if (AABBIntersect(r.pos, inv_dir, r.t, node.mn, node.mx) == FLT_MAX) return false;

	int stack[32];
	int sp = 0;
	const float initial_t = r.t;

	while (true) {
		if (node.count > 0) {
			const int end = node.left_first + node.count;
			for (int i = node.left_first; i < end; i++) {
				TriangleIntersect(r, i);
				if (r.t != initial_t) return true; // Occluder found -> early exit
			}
		} else {
			const int left_id = node.left_first;
			const BVHNode left_node  = buf_bvh[left_id];
			const BVHNode right_node = buf_bvh[left_id + 1];
			const float tx = AABBIntersect(r.pos, inv_dir, r.t, left_node.mn, left_node.mx);
			const float ty = AABBIntersect(r.pos, inv_dir, r.t, right_node.mn, right_node.mx);

			const bool hit_x = (tx != FLT_MAX);
			const bool hit_y = (ty != FLT_MAX);
			if (hit_x && hit_y) {
				if (tx <= ty) {
					stack[sp++] = left_id + 1;
					node = left_node;
				} else {
					stack[sp++] = left_id;
					node = right_node;
				}
				continue;
			} else if (hit_x) {
				node = left_node;
				continue;
			} else if (hit_y) {
				node = right_node;
				continue;
			}
		}

		if (sp == 0) return false;
		node = buf_bvh[stack[--sp]];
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
		const TriangleGeom geom = buf_tri_geom[r.obj];
		r.n = normalize(cross(geom.e1, geom.e2));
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
