#pragma once
#include<common/visible_object.hpp>
#include<common/block/block.hpp>
#include<common/control.hpp>
#include<common/camera.hpp>
#include<deque>
#include<map>
namespace block {
	bool IsCollidable(const glm::dvec3& position);
	Block* GetBlock(const glm::dvec3& position);
	glm::ivec2 GetPositionId(const glm::dvec3& position);
	bool Destroy(const Block* block);
	class Blocks :public VisibleObject {
	private:
		const glm::dvec3 anchor;
		std::deque<std::pair<int, std::deque<std::pair<int, Block*>>>>blocks;
		std::map<const Block*, std::pair<int, int>>block_positions;
		std::map<std::pair<int, int>, Block*> block_lookup;
		void RecycleBlock(Block* b);
		void RemoveXMin();
		void RemoveXMax();
		void RemoveYMin();
		void RemoveYMax();
		Block* NewBlock(const int xi, const int yi);
		Block* LookUpOrNewBlock(const int xi, const int yi, const bool keep_in_block_lookup);
		Block* LookUpOrNewBlockAndAddToChildren(const int xi, const int yi);
		void StageBlock(const int xi, const int yi, Block* b);
		void AppendXMin();
		void AppendXMax();
		void AppendYMin();
		void AppendYMax();
		bool Destroy(const int x, const int y);
		bool IsSupposedCollidable(const int x, const int y)const;
	public:
		static Blocks* instance;
		static void RegionOnXYPlane(double& x_min, double& x_max, double& y_min, double& y_max);
		bool IsCollidable(const glm::dvec2& position);
		glm::ivec2 GetPositionId(const glm::dvec2& position)const;
		Block* GetBlock(const glm::dvec2& position);
		Block* GetBlock(const int x, const int y);
		bool Destroy(const Block* block);
		Blocks(const glm::dvec3 &anchor);
		void PrepareRender()override;
	};
}