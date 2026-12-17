#include<common/rigid_body.hpp>

void RigidBody::Reset() {
	force = glm::dvec3(0);
	alpha = 0;
}

double RigidBody::GetMaxSafeDt(const double max_dt, const double max_step)const {
	const double v_len = glm::length(velocity);
	const double a_len = glm::length(force / mass);
	if (v_len * max_dt + 0.5 * a_len * max_dt * max_dt <= max_step) {
		return max_dt;
	}
	double dt = max_dt;
	if (a_len > 1e-12) {
		dt = (-v_len + std::sqrt(v_len * v_len + 2.0 * a_len * max_step)) / a_len;
	} else if (v_len > 1e-12) {
		dt = max_step / v_len;
	}
	return std::min(max_dt, dt);
}

void RigidBody::UpdateVelocity(const double secs) {
	_velocity = velocity;
	_omega = omega;
	velocity += force / mass * secs;
	omega += alpha / momentOfInertia * secs;
}

void RigidBody::UpdatePosition(const double secs) {
	_position = position;
	_theta = theta;
	position += (_velocity + velocity) * 0.5 * secs;
	theta = std::fmod(theta + (_omega + omega) * 0.5 * secs, 2.0 * PI);
}

glm::dvec3 RigidBody::GetVelocityAt(const glm::dvec3& relative_position)const {
	auto mat = matrix::RotateD(glm::dvec3(0, 0, 1), theta);
	return velocity + glm::cross(matrix::Multiply(mat, relative_position), glm::dvec3(0, 0, -1)) * omega;
}
