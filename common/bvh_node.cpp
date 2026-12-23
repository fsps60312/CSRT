#include<common/bvh_node.hpp>

bool BVHNode::enable_sbvh = true;
std::atomic<int> BVHNode::node_count(0);
std::vector<BVHNodeData>BVHNode::glob_bvh_nodes;
std::vector<BVH4NodeData>BVHNode::glob_bvh4_nodes;
std::vector<Triangle>BVHNode::glob_triangles;

namespace {
	constexpr int NUM_OBJECT_BINS = 12;
	constexpr int NUM_SPATIAL_BINS = 8;
	constexpr int MAX_DEPTH = 31;
	constexpr int MAX_SPATIAL_DEPTH = 12;
	constexpr float SPATIAL_ALPHA = 5e-4f;

	struct Bin {
		glm::vec3 mn = glm::vec3(FLT_MAX);
		glm::vec3 mx = glm::vec3(-FLT_MAX);
		int count = 0;

		inline void Add(const glm::vec3& bmn, const glm::vec3& bmx) {
			mn = glm::min(mn, bmn);
			mx = glm::max(mx, bmx);
			count++;
		}
	};

	struct SpatialBin {
		glm::vec3 mn = glm::vec3(FLT_MAX);
		glm::vec3 mx = glm::vec3(-FLT_MAX);
		int enter = 0;
		int exit = 0;

		inline void Expand(const glm::vec3& bmn, const glm::vec3& bmx) {
			mn = glm::min(mn, bmn);
			mx = glm::max(mx, bmx);
		}
	};

	inline float SurfaceArea(const glm::vec3& mn, const glm::vec3& mx) {
		const glm::vec3 d = mx - mn;
		if (d.x <= 0.0f && d.y <= 0.0f && d.z <= 0.0f) return 0.0f;
		return 2.0f * (d.x * d.y + d.x * d.z + d.y * d.z);
	}

	inline float OverlapArea(const glm::vec3& a_mn, const glm::vec3& a_mx,
		const glm::vec3& b_mn, const glm::vec3& b_mx) {
		const glm::vec3 ov_mn = glm::max(a_mn, b_mn);
		const glm::vec3 ov_mx = glm::min(a_mx, b_mx);
		if (ov_mn.x >= ov_mx.x || ov_mn.y >= ov_mx.y || ov_mn.z >= ov_mx.z) {
			return 0.0f;
		}
		return SurfaceArea(ov_mn, ov_mx);
	}

	// Conservative float32 -> IEEE-754 binary16 conversion for watertight AABBs:
	//   round_down = true  -> guarantees HalfToFloat(h) <= f (for AABB min)
	//   round_down = false -> guarantees HalfToFloat(h) >= f (for AABB max)
	inline uint16_t FloatToHalfConservative(const float f, const bool round_down) {
		constexpr float HALF_MAX = 65504.0f;
		if (f <= -HALF_MAX) return round_down ? 0xFC00u : 0xFBFFu; // -Inf or -65504
		if (f >=  HALF_MAX) return round_down ? 0x7BFFu : 0x7C00u; // +65504 or +Inf

		uint16_t h = static_cast<uint16_t>(glm::packHalf2x16(glm::vec2(f, 0.0f)) & 0xFFFFu);
		const float back = glm::unpackHalf2x16(static_cast<uint32_t>(h)).x;

		if (round_down) {
			if (back > f) {
				if ((h & 0x7FFFu) == 0u)      h = 0x8001u;
				else if ((h & 0x8000u) == 0u) h--;
				else                          h++;
			}
		} else {
			if (back < f) {
				if ((h & 0x7FFFu) == 0u)      h = 0x0001u;
				else if ((h & 0x8000u) == 0u) h++;
				else                          h--;
			}
		}
		return h;
	}

	inline uint32_t PackHalfPair(const uint16_t lo, const uint16_t hi) {
		return static_cast<uint32_t>(lo) | (static_cast<uint32_t>(hi) << 16u);
	}

	// Clips a triangle's current reference AABB against an axis-aligned split plane.
	// Uses exact triangle-edge intersections tightened against the reference's existing box.
	inline void SplitTriangleBox(
		const Triangle& tri,
		const glm::vec3& ref_mn,
		const glm::vec3& ref_mx,
		const int axis,
		const float plane_pos,
		glm::vec3& out_l_mn, glm::vec3& out_l_mx,
		glm::vec3& out_r_mn, glm::vec3& out_r_mx) {

		out_l_mn = glm::vec3(FLT_MAX);
		out_l_mx = glm::vec3(-FLT_MAX);
		out_r_mn = glm::vec3(FLT_MAX);
		out_r_mx = glm::vec3(-FLT_MAX);

		const auto& verts = tri.GetVertices();
		const glm::vec3 v[3] = {
			glm::vec3(verts[0]),
			glm::vec3(verts[1]),
			glm::vec3(verts[2])
		};

		for (int i = 0; i < 3; i++) {
			const glm::vec3& a = v[i];
			const glm::vec3& b = v[(i + 1) % 3];
			const float da = a[axis];
			const float db = b[axis];

			if (da <= plane_pos) {
				out_l_mn = glm::min(out_l_mn, a);
				out_l_mx = glm::max(out_l_mx, a);
			}
			if (da >= plane_pos) {
				out_r_mn = glm::min(out_r_mn, a);
				out_r_mx = glm::max(out_r_mx, a);
			}
			if ((da < plane_pos && db > plane_pos) || (da > plane_pos && db < plane_pos)) {
				const float t = (plane_pos - da) / (db - da);
				glm::vec3 hit = a + t * (b - a);
				hit[axis] = plane_pos;
				out_l_mn = glm::min(out_l_mn, hit);
				out_l_mx = glm::max(out_l_mx, hit);
				out_r_mn = glm::min(out_r_mn, hit);
				out_r_mx = glm::max(out_r_mx, hit);
			}
		}

		// Intersect with existing clipped reference AABB so bounds tighten monotonically
		out_l_mn = glm::max(out_l_mn, ref_mn);
		out_l_mx = glm::min(out_l_mx, ref_mx);
		out_l_mx[axis] = std::min(out_l_mx[axis], plane_pos);

		out_r_mn = glm::max(out_r_mn, ref_mn);
		out_r_mx = glm::min(out_r_mx, ref_mx);
		out_r_mn[axis] = std::max(out_r_mn[axis], plane_pos);

		// Guard against floating-point degeneracy on grazing triangles
		if (out_l_mn.x > out_l_mx.x || out_l_mn.y > out_l_mx.y || out_l_mn.z > out_l_mx.z) {
			out_l_mn = ref_mn;
			out_l_mx = ref_mx;
			out_l_mx[axis] = std::min(out_l_mx[axis], plane_pos);
		}
		if (out_r_mn.x > out_r_mx.x || out_r_mn.y > out_r_mx.y || out_r_mn.z > out_r_mx.z) {
			out_r_mn = ref_mn;
			out_r_mx = ref_mx;
			out_r_mn[axis] = std::max(out_r_mn[axis], plane_pos);
		}
	}
}

void BVHNode::ClearVectors() {
	glob_bvh_nodes.clear();
	glob_bvh4_nodes.clear();
	glob_triangles.clear();
}

int BVHNode::Verify(const int id, const int depth, int& max_depth) {
	max_depth = std::max(max_depth, depth);
	const BVHNodeData& node = glob_bvh_nodes[id];
	if (node.count > 0) {
		assert(node.left_first >= 0 && node.left_first + node.count <= (int)glob_triangles.size());
		return 1;
	}
	assert(node.count == 0);
	assert((node.left_first & 1) == 0);
	assert(node.left_first + 1 < (int)glob_bvh_nodes.size());
	return 1 + Verify(node.left_first, depth + 1, max_depth) + Verify(node.left_first + 1, depth + 1, max_depth);
}

int BVHNode::VerifyBVH4(const int id, const int depth, int& max_depth) {
	max_depth = std::max(max_depth, depth);
	assert(id >= 0 && id < (int)glob_bvh4_nodes.size());
	const BVH4NodeData& node = glob_bvh4_nodes[id];
	int visited = 1;
	for (int k = 0; k < 4; k++) {
		const int c = node.child[k];
		if (c == 0) continue;
		if (c < 0) {
			const uint32_t u = ~static_cast<uint32_t>(c);
			const int first = int(u & 0xFFFFFFu);
			const int cnt = int(u >> 24u);
			assert(cnt > 0 && cnt <= 127);
			assert(first >= 0 && first + cnt <= (int)glob_triangles.size());
			max_depth = std::max(max_depth, depth + 1);
		} else {
			assert(c < (int)glob_bvh4_nodes.size());
			visited += VerifyBVH4(c, depth + 1, max_depth);
		}
	}
	return visited;
}

int BVHNode::CollapseToBVH4(const int bvh2_id) {
	const int my_id = (int)glob_bvh4_nodes.size();
	glob_bvh4_nodes.emplace_back();

	const BVHNodeData& root2 = glob_bvh_nodes[bvh2_id];
	int children2[4];
	int num_children = 0;

	if (root2.count > 0) {
		// Degenerate tiny scene where the BVH2 root is itself a leaf
		children2[num_children++] = bvh2_id;
	} else {
		children2[num_children++] = root2.left_first;
		children2[num_children++] = root2.left_first + 1;

		// Greedily expand the largest-surface-area internal child up to 4 children (SAH-optimal collapse)
		while (num_children < 4) {
			int best_slot = -1;
			float best_area = -1.0f;
			for (int i = 0; i < num_children; i++) {
				const BVHNodeData& cn = glob_bvh_nodes[children2[i]];
				if (cn.count == 0) {
					const float area = SurfaceArea(cn.mn, cn.mx);
					if (area > best_area) {
						best_area = area;
						best_slot = i;
					}
				}
			}
			if (best_slot == -1) break;
			const BVHNodeData& exp = glob_bvh_nodes[children2[best_slot]];
			children2[best_slot] = exp.left_first;
			children2[num_children++] = exp.left_first + 1;
		}
	}

	BVH4NodeData out;
	uint16_t mnx[4] = { 0, 0, 0, 0 }, mxx[4] = { 0, 0, 0, 0 };
	uint16_t mny[4] = { 0, 0, 0, 0 }, mxy[4] = { 0, 0, 0, 0 };
	uint16_t mnz[4] = { 0, 0, 0, 0 }, mxz[4] = { 0, 0, 0, 0 };
	for (int k = 0; k < num_children; k++) {
		const BVHNodeData& cn = glob_bvh_nodes[children2[k]];
		mnx[k] = FloatToHalfConservative(cn.mn.x, true);
		mny[k] = FloatToHalfConservative(cn.mn.y, true);
		mnz[k] = FloatToHalfConservative(cn.mn.z, true);
		mxx[k] = FloatToHalfConservative(cn.mx.x, false);
		mxy[k] = FloatToHalfConservative(cn.mx.y, false);
		mxz[k] = FloatToHalfConservative(cn.mx.z, false);
		if (cn.count > 0) {
			assert(cn.count <= 127 && cn.left_first <= 0xFFFFFF);
			const uint32_t packed = (static_cast<uint32_t>(cn.count) << 24u) | static_cast<uint32_t>(cn.left_first);
			out.child[k] = static_cast<int>(~packed);
		} else {
			out.child[k] = CollapseToBVH4(children2[k]);
		}
	}
	out.bx = glm::uvec4(PackHalfPair(mnx[0], mnx[1]), PackHalfPair(mnx[2], mnx[3]),
	                    PackHalfPair(mxx[0], mxx[1]), PackHalfPair(mxx[2], mxx[3]));
	out.by = glm::uvec4(PackHalfPair(mny[0], mny[1]), PackHalfPair(mny[2], mny[3]),
	                    PackHalfPair(mxy[0], mxy[1]), PackHalfPair(mxy[2], mxy[3]));
	out.bz = glm::uvec4(PackHalfPair(mnz[0], mnz[1]), PackHalfPair(mnz[2], mnz[3]),
	                    PackHalfPair(mxz[0], mxz[1]), PackHalfPair(mxz[2], mxz[3]));

	glob_bvh4_nodes[my_id] = out;
	return my_id;
}

void BVHNode::BuildNode(
	const int id,
	std::vector<TriRef>& refs,
	const int depth,
	const float root_area,
	int& spatial_budget,
	std::vector<int>& leaf_tri_ids) {

	const int count = (int)refs.size();
	assert(count > 0);

	// Compute node AABB and reference centroid bounds
	glm::vec3 b_mn(FLT_MAX), b_mx(-FLT_MAX);
	glm::vec3 c_mn(FLT_MAX), c_mx(-FLT_MAX);
	for (int i = 0; i < count; i++) {
		b_mn = glm::min(b_mn, refs[i].mn);
		b_mx = glm::max(b_mx, refs[i].mx);
		const glm::vec3 c = 0.5f * (refs[i].mn + refs[i].mx);
		c_mn = glm::min(c_mn, c);
		c_mx = glm::max(c_mx, c);
	}

	auto make_leaf = [&]() {
		BVHNodeData& node = glob_bvh_nodes[id];
		node.mn = b_mn;
		node.mx = b_mx;
		node.left_first = (int)leaf_tri_ids.size();
		node.count = count;
		for (int i = 0; i < count; i++) {
			leaf_tri_ids.push_back(refs[i].tri_id);
		}
	};

	if (count <= 4 || depth >= MAX_DEPTH) {
		make_leaf();
		return;
	}

	// ------------------------------------------------------------------------
	// 1. Evaluate Binned Object Split (SAH on centroids)
	// ------------------------------------------------------------------------
	int obj_axis = -1;
	int obj_split_bin = -1;
	float obj_cost = FLT_MAX;
	float obj_scale = 0.0f;
	float obj_c_min = 0.0f;
	glm::vec3 obj_l_mn(FLT_MAX), obj_l_mx(-FLT_MAX);
	glm::vec3 obj_r_mn(FLT_MAX), obj_r_mx(-FLT_MAX);

	for (int axis = 0; axis < 3; axis++) {
		const float extent = c_mx[axis] - c_mn[axis];
		if (extent <= 1e-6f) continue;

		const float scale = float(NUM_OBJECT_BINS) / extent;
		const float c_min = c_mn[axis];

		Bin bins[NUM_OBJECT_BINS];
		for (int i = 0; i < count; i++) {
			const float c = 0.5f * (refs[i].mn[axis] + refs[i].mx[axis]);
			int b = int((c - c_min) * scale);
			if (b >= NUM_OBJECT_BINS) b = NUM_OBJECT_BINS - 1;
			else if (b < 0) b = 0;
			bins[b].Add(refs[i].mn, refs[i].mx);
		}

		glm::vec3 left_mn[NUM_OBJECT_BINS - 1];
		glm::vec3 left_mx[NUM_OBJECT_BINS - 1];
		float left_area[NUM_OBJECT_BINS - 1];
		int left_count[NUM_OBJECT_BINS - 1];
		glm::vec3 l_mn(FLT_MAX), l_mx(-FLT_MAX);
		int l_cnt = 0;
		for (int b = 0; b < NUM_OBJECT_BINS - 1; b++) {
			if (bins[b].count > 0) {
				l_mn = glm::min(l_mn, bins[b].mn);
				l_mx = glm::max(l_mx, bins[b].mx);
				l_cnt += bins[b].count;
			}
			left_mn[b] = l_mn;
			left_mx[b] = l_mx;
			left_count[b] = l_cnt;
			left_area[b] = l_cnt > 0 ? SurfaceArea(l_mn, l_mx) : 0.0f;
		}

		glm::vec3 r_mn(FLT_MAX), r_mx(-FLT_MAX);
		int r_cnt = 0;
		for (int b = NUM_OBJECT_BINS - 1; b > 0; b--) {
			if (bins[b].count > 0) {
				r_mn = glm::min(r_mn, bins[b].mn);
				r_mx = glm::max(r_mx, bins[b].mx);
				r_cnt += bins[b].count;
			}
			const int split = b - 1;
			if (left_count[split] > 0 && r_cnt > 0) {
				const float cost = float(left_count[split]) * left_area[split] + float(r_cnt) * SurfaceArea(r_mn, r_mx);
				if (cost < obj_cost) {
					obj_cost = cost;
					obj_axis = axis;
					obj_split_bin = split;
					obj_scale = scale;
					obj_c_min = c_min;
					obj_l_mn = left_mn[split];
					obj_l_mx = left_mx[split];
					obj_r_mn = r_mn;
					obj_r_mx = r_mx;
				}
			}
		}
	}

	// ------------------------------------------------------------------------
	// 2. Evaluate Binned Spatial Split (SBVH, Stich et al. 2009)
	//    Triggered only when object-split children have meaningful AABB overlap.
	// ------------------------------------------------------------------------
	int sp_axis = -1;
	float sp_plane = 0.0f;
	float sp_cost = FLT_MAX;
	glm::vec3 sp_l_mn(FLT_MAX), sp_l_mx(-FLT_MAX);
	glm::vec3 sp_r_mn(FLT_MAX), sp_r_mx(-FLT_MAX);
	int sp_l_cnt = 0, sp_r_cnt = 0;

	if (enable_sbvh && depth < MAX_SPATIAL_DEPTH && spatial_budget > 0 && obj_axis != -1 && root_area > 0.0f) {
		const float ov_area = OverlapArea(obj_l_mn, obj_l_mx, obj_r_mn, obj_r_mx);
		if (ov_area > SPATIAL_ALPHA * root_area) {
			for (int axis = 0; axis < 3; axis++) {
				const float extent = b_mx[axis] - b_mn[axis];
				if (extent <= 1e-6f) continue;

				const float bin_width = extent / float(NUM_SPATIAL_BINS);
				const float inv_bin_width = float(NUM_SPATIAL_BINS) / extent;
				const float a_min = b_mn[axis];

				SpatialBin sbins[NUM_SPATIAL_BINS];
				for (int i = 0; i < count; i++) {
					const TriRef& ref = refs[i];
					int b0 = int((ref.mn[axis] - a_min) * inv_bin_width);
					int b1 = int((ref.mx[axis] - a_min) * inv_bin_width);
					b0 = std::max(0, std::min(NUM_SPATIAL_BINS - 1, b0));
					b1 = std::max(b0, std::min(NUM_SPATIAL_BINS - 1, b1));

					sbins[b0].enter++;
					sbins[b1].exit++;

					if (b0 == b1) {
						sbins[b0].Expand(ref.mn, ref.mx);
					} else {
						glm::vec3 cur_mn = ref.mn;
						glm::vec3 cur_mx = ref.mx;
						const Triangle& tri = glob_triangles[ref.tri_id];
						for (int b = b0; b < b1; b++) {
							const float plane = a_min + float(b + 1) * bin_width;
							glm::vec3 l_mn, l_mx, r_mn, r_mx;
							SplitTriangleBox(tri, cur_mn, cur_mx, axis, plane, l_mn, l_mx, r_mn, r_mx);
							sbins[b].Expand(l_mn, l_mx);
							cur_mn = r_mn;
							cur_mx = r_mx;
						}
						sbins[b1].Expand(cur_mn, cur_mx);
					}
				}

				glm::vec3 left_mn[NUM_SPATIAL_BINS - 1];
				glm::vec3 left_mx[NUM_SPATIAL_BINS - 1];
				float left_area[NUM_SPATIAL_BINS - 1];
				int left_count[NUM_SPATIAL_BINS - 1];
				glm::vec3 l_mn(FLT_MAX), l_mx(-FLT_MAX);
				int l_cnt = 0;
				for (int b = 0; b < NUM_SPATIAL_BINS - 1; b++) {
					l_cnt += sbins[b].enter;
					if (sbins[b].mn.x <= sbins[b].mx.x) {
						l_mn = glm::min(l_mn, sbins[b].mn);
						l_mx = glm::max(l_mx, sbins[b].mx);
					}
					left_mn[b] = l_mn;
					left_mx[b] = l_mx;
					left_count[b] = l_cnt;
					left_area[b] = (l_cnt > 0 && l_mn.x <= l_mx.x) ? SurfaceArea(l_mn, l_mx) : 0.0f;
				}

				glm::vec3 r_mn(FLT_MAX), r_mx(-FLT_MAX);
				int r_cnt = 0;
				for (int b = NUM_SPATIAL_BINS - 1; b > 0; b--) {
					r_cnt += sbins[b].exit;
					if (sbins[b].mn.x <= sbins[b].mx.x) {
						r_mn = glm::min(r_mn, sbins[b].mn);
						r_mx = glm::max(r_mx, sbins[b].mx);
					}
					const int split = b - 1;
					const int lc = left_count[split];
					const int rc = r_cnt;
					const int extra_refs = lc + rc - count;
					if (lc > 0 && rc > 0 && (lc < count || rc < count) && extra_refs <= spatial_budget) {
						const float r_area = (r_mn.x <= r_mx.x) ? SurfaceArea(r_mn, r_mx) : 0.0f;
						const float cost = float(lc) * left_area[split] + float(rc) * r_area;
						if (cost < sp_cost) {
							sp_cost = cost;
							sp_axis = axis;
							sp_plane = a_min + float(split + 1) * bin_width;
							sp_l_mn = left_mn[split];
							sp_l_mx = left_mx[split];
							sp_r_mn = r_mn;
							sp_r_mx = r_mx;
							sp_l_cnt = lc;
							sp_r_cnt = rc;
						}
					}
				}
			}
		}
	}

	const bool use_spatial = (sp_axis != -1 && sp_cost < obj_cost);
	const float best_cost = use_spatial ? sp_cost : obj_cost;

	// If splitting isn't cheaper than keeping a small leaf, stop early
	const float parent_area = SurfaceArea(b_mn, b_mx);
	if (count <= 8 && ((obj_axis == -1 && sp_axis == -1) || best_cost >= float(count) * parent_area)) {
		make_leaf();
		return;
	}

	std::vector<TriRef> left_refs;
	std::vector<TriRef> right_refs;

	if (use_spatial) {
		left_refs.reserve(sp_l_cnt);
		right_refs.reserve(sp_r_cnt);

		// Track unsplitting candidate boxes to avoid duplicating refs that don't actually help SAH
		glm::vec3 cur_l_mn = sp_l_mn, cur_l_mx = sp_l_mx;
		glm::vec3 cur_r_mn = sp_r_mn, cur_r_mx = sp_r_mx;
		int cur_lc = sp_l_cnt, cur_rc = sp_r_cnt;
		int dups_used = 0;

		for (int i = 0; i < count; i++) {
			const TriRef& ref = refs[i];
			if (ref.mx[sp_axis] <= sp_plane) {
				left_refs.push_back(ref);
			} else if (ref.mn[sp_axis] >= sp_plane) {
				right_refs.push_back(ref);
			} else {
				// Reference straddles sp_plane: compare keeping in both vs unsplitting into left or right only
				const glm::vec3 ul_mn = glm::min(cur_l_mn, ref.mn);
				const glm::vec3 ul_mx = glm::max(cur_l_mx, ref.mx);
				const glm::vec3 ur_mn = glm::min(cur_r_mn, ref.mn);
				const glm::vec3 ur_mx = glm::max(cur_r_mx, ref.mx);

				const float area_l = SurfaceArea(cur_l_mn, cur_l_mx);
				const float area_r = SurfaceArea(cur_r_mn, cur_r_mx);
				const float c_both = area_l * float(cur_lc) + area_r * float(cur_rc);
				const float c_left = SurfaceArea(ul_mn, ul_mx) * float(cur_lc) + area_r * float(cur_rc - 1);
				const float c_right = area_l * float(cur_lc - 1) + SurfaceArea(ur_mn, ur_mx) * float(cur_rc);

				if (c_left <= c_both && c_left <= c_right) {
					left_refs.push_back(ref);
					cur_l_mn = ul_mn;
					cur_l_mx = ul_mx;
					cur_rc--;
				} else if (c_right <= c_both) {
					right_refs.push_back(ref);
					cur_r_mn = ur_mn;
					cur_r_mx = ur_mx;
					cur_lc--;
				} else if (dups_used < spatial_budget) {
					glm::vec3 l_mn, l_mx, r_mn, r_mx;
					SplitTriangleBox(glob_triangles[ref.tri_id], ref.mn, ref.mx, sp_axis, sp_plane, l_mn, l_mx, r_mn, r_mx);
					left_refs.push_back({ l_mn, l_mx, ref.tri_id });
					right_refs.push_back({ r_mn, r_mx, ref.tri_id });
					dups_used++;
				} else {
					// Budget exhausted: send to closer side
					if (0.5f * (ref.mn[sp_axis] + ref.mx[sp_axis]) <= sp_plane) {
						left_refs.push_back(ref);
					} else {
						right_refs.push_back(ref);
					}
				}
			}
		}

		// Safety fallback if unsplitting emptied one side or made no progress
		if (left_refs.empty() || right_refs.empty() ||
			((int)left_refs.size() >= count && (int)right_refs.size() >= count)) {
			left_refs.clear();
			right_refs.clear();
			const int half = count / 2;
			left_refs.assign(refs.begin(), refs.begin() + half);
			right_refs.assign(refs.begin() + half, refs.end());
		} else {
			const int net_dups = std::max(0, (int)left_refs.size() + (int)right_refs.size() - count);
			spatial_budget = std::max(0, spatial_budget - net_dups);
		}
	} else {
		// Object split
		left_refs.reserve(count / 2 + 1);
		right_refs.reserve(count / 2 + 1);
		if (obj_axis != -1) {
			for (int i = 0; i < count; i++) {
				const float c = 0.5f * (refs[i].mn[obj_axis] + refs[i].mx[obj_axis]);
				int b = int((c - obj_c_min) * obj_scale);
				if (b >= NUM_OBJECT_BINS) b = NUM_OBJECT_BINS - 1;
				else if (b < 0) b = 0;
				if (b <= obj_split_bin) left_refs.push_back(refs[i]);
				else right_refs.push_back(refs[i]);
			}
		}
		if (left_refs.empty() || right_refs.empty()) {
			left_refs.clear();
			right_refs.clear();
			const int half = count / 2;
			left_refs.assign(refs.begin(), refs.begin() + half);
			right_refs.assign(refs.begin() + half, refs.end());
		}
	}

	// Free current node's ref vector before recursing to keep peak memory small
	{
		std::vector<TriRef>().swap(refs);
	}

	const int lch_id = node_count.fetch_add(2, std::memory_order_relaxed);
	const int rch_id = lch_id + 1;
	assert((lch_id & 1) == 0);
	assert(rch_id < (int)glob_bvh_nodes.size());

	{
		BVHNodeData& node = glob_bvh_nodes[id];
		node.mn = b_mn;
		node.mx = b_mx;
		node.left_first = lch_id;
		node.count = 0;
	}

	BuildNode(lch_id, left_refs, depth + 1, root_area, spatial_budget, leaf_tri_ids);
	BuildNode(rch_id, right_refs, depth + 1, root_area, spatial_budget, leaf_tri_ids);
}

void BVHNode::Build() {
	const int n = (int)glob_triangles.size();
	if (n == 0) {
		glob_bvh_nodes.assign(2, BVHNodeData());
		glob_bvh4_nodes.assign(1, BVH4NodeData());
		return;
	}

	// Allow up to 35% extra triangle references from SBVH spatial splits.
	int spatial_budget = enable_sbvh ? std::max(64, n / 3) : 0;
	const int max_refs = n + spatial_budget;
	// Index 0 = root, index 1 = unused padding so sibling pairs (2,3), (4,5), ... are 64-byte aligned.
	const int max_nodes = std::max(2, 2 * max_refs + 4);
	glob_bvh_nodes.resize(max_nodes);
	node_count.store(2, std::memory_order_relaxed);

	static std::vector<int> leaf_tri_ids;
	static std::vector<Triangle> sorted_triangles;

	std::vector<TriRef> root_refs(n);
	glm::vec3 root_mn(FLT_MAX), root_mx(-FLT_MAX);
	for (int i = 0; i < n; i++) {
		AABB box;
		box.AddTriangle(glob_triangles[i]);
		root_refs[i] = { box.GetMn(), box.GetMx(), i };
		root_mn = glm::min(root_mn, box.GetMn());
		root_mx = glm::max(root_mx, box.GetMx());
	}
	const float root_area = SurfaceArea(root_mn, root_mx);

	leaf_tri_ids.clear();
	leaf_tri_ids.reserve(max_refs);

	BuildNode(0, root_refs, 0, root_area, spatial_budget, leaf_tri_ids);

	const int used_nodes = node_count.load(std::memory_order_relaxed);
	glob_bvh_nodes.resize(used_nodes);

	sorted_triangles.clear();
	sorted_triangles.reserve(leaf_tri_ids.size());
	for (const int tid : leaf_tri_ids) {
		sorted_triangles.push_back(glob_triangles[tid]);
	}
	glob_triangles.swap(sorted_triangles);

	// Collapse binary SBVH/SAH tree into 4-wide SoA BVH4 for GPU traversal
	glob_bvh4_nodes.clear();
	glob_bvh4_nodes.reserve(std::max(1, used_nodes / 2));
	CollapseToBVH4(0);
}
