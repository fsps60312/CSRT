#pragma once
#include<common/visible_object.hpp>
#include<common/control.hpp>
#include<vector>
#include<cmath>

namespace pod {
	namespace drill {
		class Blade :public VisibleObject {
		private:
			const double radius;
			const double rotate_angle, cone_angle, attack_angle;
			VisibleObject* blade, * support;
			std::vector<Triangle>GetBladeTriangles()const;
			std::vector<Triangle>GetSupportTriangles()const;
		public:
			void SetFoldState(const double fold_state);
			Blade(const double radius, const double rotate_angle, const double cone_angle, const double attack_angle);
		};
	}
}
