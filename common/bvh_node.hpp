#pragma once
#include<glm/glm.hpp>
#include<common/aabb.hpp>
#include<common/triangle.hpp>
#include<common/material.hpp>
#include<vector>
#include<atomic>
#include<cmath>
#include<algorithm>
#include<cfloat>
#include<cassert>

// Compact 32-byte BVH node matching GLSL std430 layout directly (zero CPU repacking).
// Sibling pairs (2k, 2k+1) occupy a single 64-byte GPU cache line.
struct alignas(16) BVHNodeData {
	glm::vec3 mn = glm::vec3(FLT_MAX);
	int left_first = -1; // internal (count == 0): left child index (right is left_first + 1); leaf (count > 0): first triangle index
	glm::vec3 mx = glm::vec3(-FLT_MAX);
	int count = 0;       // 0 = internal node; > 0 = leaf triangle count
};
static_assert(sizeof(BVHNodeData) == 32, "BVHNodeData must be 32 bytes for std430 alignment");

class BVHNode {
public:
	// Toggle for A/B benchmarking Spatial-Split BVH (SBVH) vs standard object-split SAH.
	static bool enable_sbvh;
#pragma region buffer
	static std::vector<BVHNodeData>glob_bvh_nodes;
	static std::vector<Triangle>glob_triangles;
#pragma endregion
private:
	struct TriRef {
		glm::vec3 mn;
		glm::vec3 mx;
		int tri_id;
	};
	static std::atomic<int> node_count;
	static void BuildNode(const int id,
		std::vector<TriRef>& refs,
		const int depth,
		const float root_area,
		int& spatial_budget,
		std::vector<int>& leaf_tri_ids);
public:
	static void ClearVectors();
	static void Build();
	static int Verify(const int id, const int depth, int& max_depth);
};
