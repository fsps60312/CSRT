#pragma once
#include<common/visible_object.hpp>
#include<common/effects/gravels_parent.hpp>
#include<common/rigid_body.hpp>
#include<common/mylib.hpp>
#include<common/block/blocks.hpp>

namespace effects {
	class Gravel :public VisibleObject {
	public:
		static GravelsParent* gravels_parent;
		static void AddGravel(const glm::dvec3& initial_position, const glm::dvec3& initial_speed);
	private:
		RigidBody rb;
		const double omega_x, omega_y, omega_z;
		double theta_x, theta_y, theta_z;
		std::vector<Triangle>GetTriangles()const;
		glm::dmat4 GetTransform()const;
	public:
		void ResetForces()override;
		void ComputeForces()override;
		void UpdateVelocity(const double secs)override;
		void UpdatePosition(const double secs)override;
		void PrepareRender()override;
		Gravel(const glm::dvec3& initial_position, const glm::dvec3& initial_speed);
	};
}
