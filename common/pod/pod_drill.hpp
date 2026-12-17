#pragma once
#include<common/visible_object.hpp>
#include<common/control.hpp>
#include<common/pod/pod_interface.hpp>
#include<common/pod/pod_drill_blade.hpp>
#include<vector>
#include<cmath>

namespace pod {
	class PodDrill :public VisibleObject {
	private:
		PodInterface* pod;
		double fold_state = 0, fold_target = 0;
		const double radius, cone_angle;
		glm::dmat4 basic_transform;
		std::vector<drill::Blade*>blades;
		void SetFoldState(const double fold_state);
	public:
		void SetFoldTarget(const double fold_target);
		double GetFoldState()const;
		void UpdatePosition(const double secs)override;
		void PrepareRender()override;
		PodDrill(PodInterface* pod, const double radius, const int blade_count, const glm::dmat4& basic_transform);
	};
}
