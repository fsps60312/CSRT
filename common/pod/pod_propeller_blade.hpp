#pragma once
#include<common/visible_object.hpp>
#include<common/mylib.hpp>
#include<common/control.hpp>
#include<cmath>
#include<map>
#include<vector>

namespace pod {
	namespace propeller {
		class Blade :public VisibleObject {
		public:
			class Description {
			public:
				std::vector<glm::dvec3>vertices;
				Description(const std::vector<glm::dvec3>& vertices);
			};
			enum class Types { BasicTriangle };
		private:
			double fold_angle = 0;
			const double turn_down_angle;
			const double cycle_angle;
			glm::dmat4 GetTransform()const;
			std::vector<Triangle>GetTriangles(const Types type, const double radius, const double reversed);
		public:
			const static std::map<Types, Description>descriptions;
			void SetFoldAngle(const double theta);
			Blade(const Types type, const double radius, const double cycle_angle, const double turn_down_angle, const double reversed);
		};
	}
}
