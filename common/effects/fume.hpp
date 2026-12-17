#pragma once
#include<common/visible_object.hpp>
#include<common/effects/fumes_parent.hpp>
#include<common/mylib.hpp>
#include<common/control.hpp>
#include<cmath>

namespace effects {
	class Fume :public VisibleObject {
	public:
		static FumesParent* fumes_parent;
		static void AddFume(const glm::dvec3& initial_position, const glm::dvec3& speed, const double initial_radius, const double final_radius, const double initial_alpha, const double period);
	private:
		const glm::dvec3 speed;
		const double initial_radius, final_radius;
		const double total_period;
		const double omega, initial_alpha;
		double theta;
		int material_counter;
		glm::dvec3 position;
		double time_passed;
		std::vector<Triangle>GetTriangles();
		glm::dmat4 GetTransform()const;
		int GetMaterial();
	public:
		void UpdatePosition(const double secs)override;
		void PrepareRender()override;
		Fume(const glm::dvec3& initial_position, const glm::dvec3& speed, const double initial_radius, const double final_radius, const double initial_alpha, const double period);
	};
}
