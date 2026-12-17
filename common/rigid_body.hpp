#pragma once
#include<glm/glm.hpp>
#include<common/control.hpp>
#include<common/matrix_d.hpp>
#include<algorithm>
#include<cmath>

class RigidBody {
public:
	glm::dvec3 position = glm::dvec3(0);
	glm::dvec3 velocity = glm::dvec3(0);
	glm::dvec3 force = glm::dvec3(0);
	double theta = 0;
	double omega = 0;
	double alpha = 0;

	glm::dvec3 _position = glm::dvec3(0);
	glm::dvec3 _velocity = glm::dvec3(0);
	double _theta = 0;
	double _omega = 0;

	double mass = 1;
	double momentOfInertia = 1.0 / 6 * 10; //rectangle's inertia: 1/12 m * (w*2 + h*2)

	glm::dvec3 GetVelocityAt(const glm::dvec3& relative_position)const;
	double GetMaxSafeDt(const double max_dt, const double max_step)const;
	void UpdateVelocity(const double secs);
	void UpdatePosition(const double secs);
	void Reset();
};
