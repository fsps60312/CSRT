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

class BVHNode {
public:
#pragma region buffer
	static std::vector<glm::ivec3>glob_bvh_nodes;
	static std::vector<AABB>glob_bvh_aabbs;
	static std::vector<glm::ivec2>glob_tri_ranges;
	static std::vector<Triangle>glob_triangles;
#pragma endregion
private:
	static std::atomic<int> node_count;
	static void BuildRange(const int id, const int l, const int r, const int depth,
		std::vector<int>& tri_ids,
		const std::vector<AABB>& tri_aabbs,
		const std::vector<glm::vec3>& tri_centroids);
public:
	static void ClearVectors();
	static void Build();
	static int Verify(const int id, const int depth, int& max_depth);
};
