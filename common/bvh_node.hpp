#pragma once
#include<glm/glm.hpp>
#include<glm/packing.hpp>
#include<common/aabb.hpp>
#include<common/triangle.hpp>
#include<common/material.hpp>
#include<vector>
#include<atomic>
#include<cmath>
#include<algorithm>
#include<cfloat>
#include<cstdint>
#include<cassert>

// Compact 32-byte binary BVH node (intermediate tree built by SBVH/SAH).
struct alignas(16) BVHNodeData {
	glm::vec3 mn = glm::vec3(FLT_MAX);
	int left_first = -1; // internal (count == 0): left child index (right is left_first + 1); leaf (count > 0): first triangle index
	glm::vec3 mx = glm::vec3(-FLT_MAX);
	int count = 0;       // 0 = internal node; > 0 = leaf triangle count
};
static_assert(sizeof(BVHNodeData) == 32, "BVHNodeData must be 32 bytes for std430 alignment");

// Compact 64-byte SoA 4-wide BVH node with conservative FP16 child AABBs
// (occupies ONE exact 64-byte L3 cache line for all 4 children).
// Bounds packing (each uint packs 2 half-floats via packHalf2x16):
//   bx = (min_x[0..1], min_x[2..3], max_x[0..1], max_x[2..3])
//   by = (min_y[0..1], min_y[2..3], max_y[0..1], max_y[2..3])
//   bz = (min_z[0..1], min_z[2..3], max_z[0..1], max_z[2..3])
// Child encoding:
//   child[i] == 0 : empty slot (root is index 0, never referenced as a child)
//   child[i] >  0 : internal BVH4 node index
//   child[i] <  0 : leaf encoded as ~((count << 24) | first_tri)
struct alignas(16) BVH4NodeData {
	glm::uvec4 bx = glm::uvec4(0u);
	glm::uvec4 by = glm::uvec4(0u);
	glm::uvec4 bz = glm::uvec4(0u);
	glm::ivec4 child = glm::ivec4(0);
};
static_assert(sizeof(BVH4NodeData) == 64, "BVH4NodeData must be 64 bytes (1 L3 cache line)");

class BVHNode {
public:
	// Toggle for A/B benchmarking Spatial-Split BVH (SBVH) vs standard object-split SAH.
	static bool enable_sbvh;
#pragma region buffer
	static std::vector<BVHNodeData>glob_bvh_nodes;
	static std::vector<BVH4NodeData>glob_bvh4_nodes;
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
	static int CollapseToBVH4(const int bvh2_id);
public:
	static void ClearVectors();
	static void Build();
	static int Verify(const int id, const int depth, int& max_depth);
	static int VerifyBVH4(const int id, const int depth, int& max_depth);
};
