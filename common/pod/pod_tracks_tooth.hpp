#pragma once
#include<common/visible_object.hpp>
#include<common/matrix_d.hpp>
#include<glm/glm.hpp>
#include<vector>

namespace pod {
	namespace tracks {
		class Tooth :public VisibleObject {
		private:
			glm::vec3 position;
			std::vector<Triangle>GetTriangles()const;
		public:
			Tooth(const glm::vec3& position);
			glm::vec3 GetPosition()const;
			void SetPosition(const glm::vec3& position);
		};
	}
}
