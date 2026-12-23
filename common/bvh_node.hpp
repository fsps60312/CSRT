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

// Compact 32-byte binary BVH node (intermediate tree built by SBVH/SAH).
struct alignas(16) BVHNodeData {
	glm::vec3 mn = glm::vec3(FLT_MAX);
	int left_first = -1; // internal (count == 0): left child index (right is left_first + 1); leaf (count > 0): first triangle index
	glm::vec3 mx = glm::vec3(-FLT_MAX);
	int count = 0;       // 0 = internal node; > 0 = leaf triangle count
};
static_assert(sizeof(BVHNodeData) == 32, "BVHNodeData must be 32 bytes for std430 alignment");

// Compact 128-byte SoA 4-wide BVH node matching GLSL std430 layout (exact 2 x 64-byte L3 cache lines).
// Child encoding:
//   child[i] == 0 : empty slot (root is index 0, never referenced as a child)
//   child[i] >  0 : internal BVH4 node index
//   child[i] <  0 : leaf encoded as ~((count << 24) | first_tri)
struct alignas(16) BVH4NodeData {
	glm::vec4 min_x = glm::vec4(0.0f);
	glm::vec4 min_y = glm::vec4(0.0f);
	glm::vec4 min_z = glm::vec4(0.0f);
	glm::vec4 max_x = glm::vec4(0.0f);
	glm::vec4 max_y = glm::vec4(0.0f);
	glm::vec4 max_z = glm::vec4(0.0f);
	glm::ivec4 child = glm::ivec4(0);
	glm::ivec4 _pad  = glm::ivec4(0);
};
static_assert(sizeof(BVH4NodeData) == 128, "BVH4NodeData must be 128 bytes for 64B cache-line alignment");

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
