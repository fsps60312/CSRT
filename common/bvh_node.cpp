#include<common/bvh_node.hpp>
#include<thread>

std::atomic<int> BVHNode::node_count(0);
std::vector<glm::ivec3>BVHNode::glob_bvh_nodes;
std::vector<AABB>BVHNode::glob_bvh_aabbs;
std::vector<glm::ivec2>BVHNode::glob_tri_ranges;
std::vector<Triangle>BVHNode::glob_triangles;

namespace {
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

	inline float SurfaceArea(const glm::vec3& mn, const glm::vec3& mx) {
		const glm::vec3 d = mx - mn;
		return 2.0f * (d.x * d.y + d.x * d.z + d.y * d.z);
	}
}

void BVHNode::ClearVectors() {
	glob_bvh_nodes.clear();
	glob_bvh_aabbs.clear();
	glob_tri_ranges.clear();
	glob_triangles.clear();
}

int BVHNode::Verify(const int id, const int depth, int& max_depth) {
	max_depth = std::max(max_depth, depth);
	const int l_id = glob_bvh_nodes[id].x;
	const int r_id = glob_bvh_nodes[id].y;
	if (l_id == -1 && r_id == -1) {
		return 1;
	}
	assert(l_id != -1 && r_id != -1);
	assert((l_id ^ 1) == r_id);
	assert(glob_bvh_nodes[l_id].z == id);
	assert(glob_bvh_nodes[r_id].z == id);
	assert(glob_tri_ranges[l_id].x == glob_tri_ranges[id].x);
	assert(glob_tri_ranges[l_id].y + 1 == glob_tri_ranges[r_id].x);
	assert(glob_tri_ranges[r_id].y == glob_tri_ranges[id].y);
	return 1 + Verify(l_id, depth + 1, max_depth) + Verify(r_id, depth + 1, max_depth);
}

void BVHNode::BuildRange(
	const int id,
	const int l,
	const int r,
	const int depth,
	std::vector<int>& tri_ids,
	const std::vector<AABB>& tri_aabbs,
	const std::vector<glm::vec3>& tri_centroids) {

	assert(0 <= l && l <= r && r < (int)glob_triangles.size());
	glob_tri_ranges[id] = glm::ivec2(l, r);

	// Compute node AABB and centroid bounds in a single pass
	AABB node_aabb;
	glm::vec3 c_mn(FLT_MAX), c_mx(-FLT_MAX);
	for (int i = l; i <= r; i++) {
		const int tid = tri_ids[i];
		node_aabb.AddAABB(tri_aabbs[tid]);
		const glm::vec3& c = tri_centroids[tid];
		c_mn = glm::min(c_mn, c);
		c_mx = glm::max(c_mx, c);
	}
	glob_bvh_aabbs[id] = node_aabb;

	const int count = r - l + 1;
	if (count <= 2 || depth >= 31) {
		return;
	}

	// Binned SAH split (no heap allocations, O(N) per node)
	constexpr int NUM_BINS = 12;
	int best_axis = -1;
	int best_split_bin = -1;
	float best_cost = FLT_MAX;
	float best_scale = 0.0f;
	float best_c_min = 0.0f;

	for (int axis = 0; axis < 3; axis++) {
		const float extent = c_mx[axis] - c_mn[axis];
		if (extent <= 1e-6f) continue;

		const float scale = float(NUM_BINS) / extent;
		const float c_min = c_mn[axis];

		Bin bins[NUM_BINS];
		for (int i = l; i <= r; i++) {
			const int tid = tri_ids[i];
			int b = int((tri_centroids[tid][axis] - c_min) * scale);
			if (b >= NUM_BINS) b = NUM_BINS - 1;
			else if (b < 0) b = 0;
			bins[b].Add(tri_aabbs[tid].GetMn(), tri_aabbs[tid].GetMx());
		}

		float left_area[NUM_BINS - 1];
		int left_count[NUM_BINS - 1];
		glm::vec3 l_mn(FLT_MAX), l_mx(-FLT_MAX);
		int l_cnt = 0;
		for (int b = 0; b < NUM_BINS - 1; b++) {
			if (bins[b].count > 0) {
				l_mn = glm::min(l_mn, bins[b].mn);
				l_mx = glm::max(l_mx, bins[b].mx);
				l_cnt += bins[b].count;
			}
			left_count[b] = l_cnt;
			left_area[b] = l_cnt > 0 ? SurfaceArea(l_mn, l_mx) : 0.0f;
		}

		glm::vec3 r_mn(FLT_MAX), r_mx(-FLT_MAX);
		int r_cnt = 0;
		for (int b = NUM_BINS - 1; b > 0; b--) {
			if (bins[b].count > 0) {
				r_mn = glm::min(r_mn, bins[b].mn);
				r_mx = glm::max(r_mx, bins[b].mx);
				r_cnt += bins[b].count;
			}
			const int split = b - 1;
			if (left_count[split] > 0 && r_cnt > 0) {
				const float cost = float(left_count[split]) * left_area[split] + float(r_cnt) * SurfaceArea(r_mn, r_mx);
				if (cost < best_cost) {
					best_cost = cost;
					best_axis = axis;
					best_split_bin = split;
					best_scale = scale;
					best_c_min = c_min;
				}
			}
		}
	}

	int mid = (l + r) / 2;
	if (best_axis != -1) {
		auto it = std::partition(tri_ids.begin() + l, tri_ids.begin() + r + 1,
			[best_axis, best_split_bin, best_scale, best_c_min, &tri_centroids, NUM_BINS](const int tid) {
				int b = int((tri_centroids[tid][best_axis] - best_c_min) * best_scale);
				if (b >= NUM_BINS) b = NUM_BINS - 1;
				else if (b < 0) b = 0;
				return b <= best_split_bin;
			});
		mid = int(it - tri_ids.begin()) - 1;
		if (mid < l || mid >= r) {
			mid = (l + r) / 2;
		}
	}

	// Lock-free allocation from pre-sized flat arrays (always even/odd sibling pair)
	const int lch_id = node_count.fetch_add(2, std::memory_order_relaxed);
	const int rch_id = lch_id ^ 1;
	assert((lch_id & 1) == 0);
	assert(rch_id < (int)glob_bvh_nodes.size());

	glob_bvh_nodes[lch_id] = glm::ivec3(-1, -1, id);
	glob_bvh_nodes[rch_id] = glm::ivec3(-1, -1, id);
	glob_bvh_nodes[id].x = lch_id;
	glob_bvh_nodes[id].y = rch_id;

	if (count > 8192) {
		std::thread l_thread([lch_id, l, mid, depth, &tri_ids, &tri_aabbs, &tri_centroids]() {
			BuildRange(lch_id, l, mid, depth + 1, tri_ids, tri_aabbs, tri_centroids);
		});
		BuildRange(rch_id, mid + 1, r, depth + 1, tri_ids, tri_aabbs, tri_centroids);
		l_thread.join();
	} else {
		BuildRange(lch_id, l, mid, depth + 1, tri_ids, tri_aabbs, tri_centroids);
		BuildRange(rch_id, mid + 1, r, depth + 1, tri_ids, tri_aabbs, tri_centroids);
	}
}

void BVHNode::Build() {
	const int n = (int)glob_triangles.size();
	if (n == 0) {
		glob_bvh_nodes.assign(2, glm::ivec3(-1));
		glob_bvh_aabbs.assign(2, AABB());
		glob_tri_ranges.assign(2, glm::ivec2(0, -1));
		return;
	}

	// A binary tree with n leaves has at most 2n - 1 nodes (+1 dummy slot at index 0 -> 2n)
	const int max_nodes = std::max(2, 2 * n);
	glob_bvh_nodes.assign(max_nodes, glm::ivec3(-1));
	glob_bvh_aabbs.resize(max_nodes);
	glob_tri_ranges.assign(max_nodes, glm::ivec2(-1));
	node_count.store(2, std::memory_order_relaxed);

	// Reuse scratch buffers across frames to avoid repeated heap allocations
	static std::vector<int> tri_ids;
	static std::vector<AABB> tri_aabbs;
	static std::vector<glm::vec3> tri_centroids;
	static std::vector<Triangle> sorted_triangles;

	tri_ids.resize(n);
	tri_aabbs.resize(n);
	tri_centroids.resize(n);
	for (int i = 0; i < n; i++) {
		tri_ids[i] = i;
		AABB box;
		box.AddTriangle(glob_triangles[i]);
		tri_aabbs[i] = box;
		tri_centroids[i] = 0.5f * (box.GetMn() + box.GetMx());
	}

	BuildRange(1, 0, n - 1, 0, tri_ids, tri_aabbs, tri_centroids);

	const int used_nodes = node_count.load(std::memory_order_relaxed);
	glob_bvh_nodes.resize(used_nodes);
	glob_bvh_aabbs.resize(used_nodes);
	glob_tri_ranges.resize(used_nodes);

	sorted_triangles.clear();
	sorted_triangles.reserve(n);
	for (int i = 0; i < n; i++) {
		sorted_triangles.push_back(glob_triangles[tri_ids[i]]);
	}
	glob_triangles.swap(sorted_triangles);
}
