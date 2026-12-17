#include<common/pod/pod_tracks_gear.hpp>
#include<common/pod/pod_tracks_track.hpp>
namespace pod {
	namespace tracks {
		void Gear::ApplyTranslate(const glm::dvec3& offset) {
			rb.position += offset;
			rb.theta += std::abs(offset.x) / radius;
		}
		block::Block* Gear::GetCollided()const {
			return collided;
		}
		void Gear::Rotate(const double len) {
			rb.theta += len / radius;
		}
		bool Gear::IsOnGround() const {
			return on_ground_countdown > 0;
		}
		void Gear::ResetForces() {
			rb.Reset();
			back_to_track_dv = 0;
		}
		void Gear::ApplyReactForceWithPod() {
			const glm::dvec3& f = GetReactForce();
			///minimize: (px+a*fx)^2+(py+a*fy)^2
			///2(px+a*fx)*fx+2(py+a*fy)*fy=0
			///px*fx+a*fx*fx+py*fy+a*fy*fy=0
			///a=-(px*fx+py*fy)/(fx*fx+fy*fy)
			if ((f.x * f.x + f.y * f.y) > 1e-9) {
				const glm::dvec3& vec = GetDefaultPosition() - pod->GetRigidBody()->position;
				const double a = glm::dot(vec, f) / glm::length(f);
				const glm::dvec3& forceArm = vec - f * a;
				const double torque = glm::cross(forceArm, f).z;
				//System.Diagnostics.Trace.WriteLine($"torque: {torque}");
				pod->GetRigidBody()->alpha += torque;
			}
			pod->GetRigidBody()->force += f;
			rb.force -= f;
		}
		void Gear::ComputeForces() {
			ApplyReactForceWithPod();
			rb.force += glm::dvec3(0, -rb.mass * constants::gravity, 0);
		}
		double Gear::GetMaxSafeDt(const double max_dt)const {
			return rb.GetMaxSafeDt(std::min(max_dt, 1e-3), radius / 5.0);
		}
		void Gear::UpdateVelocity(const double secs) {
			rb.UpdateVelocity(secs);
		}
		void Gear::RotateYAlongWithPod() {
			const glm::dmat4& mat_y = pod->GetMatrixY(), & mat_z = pod->GetMatrixZ(), & mat_t = pod->GetMatrixT();
			const glm::dmat4& mat_trans = mat_t * mat_z * mat_y * matrix::Inverse(mat_t * mat_z * pre_matrix_y);
			const glm::dvec3& new_position = matrix::Multiply(mat_trans, rb.position);
			rb.position = new_position;
			pre_matrix_y = mat_y;
			pre_matrix_z = mat_z;
		}
		void Gear::MoveGearBackToTouchSurface(const glm::dvec3& offset) {
			double l = 0, r = 1;
			while (r - l > 1e-9) {
				double mid = (l + r) / 2;
				if (block::IsCollidable(rb.position + offset * mid))r = mid;
				else l = mid;
			}
			rb.position += offset * (-1 + r);
		}
		void Gear::InverseVelocityIfCollideWithBlocks() {
			if (block::IsCollidable(rb.position))return; // inside a block, no respond
			const double bounce_coe = 0.1;
			const double friction_coe = 0.5;
			for (const glm::dvec3& offset : { glm::dvec3(-radius,0,0),glm::dvec3(radius,0,0),glm::dvec3(0,-radius,0),glm::dvec3(0,radius,0) }) {
				const glm::dvec3& dir = glm::normalize(offset);
				if (block::IsCollidable(rb.position + offset)) {
					collided = block::GetBlock(rb.position + offset);
					MoveGearBackToTouchSurface(offset);
					const double sub_velocity_length = glm::dot(rb.velocity, dir);
					if (sub_velocity_length > 0) {
						if (std::abs(-1 - dir.y) < 1e-9)on_ground_countdown = 0.1; // downward collision
						const double dv = (1.0 + bounce_coe) * sub_velocity_length;
						rb.velocity -= dir * dv;
						{
							const glm::dvec3& hori_speed_dir = glm::cross(dir, glm::dvec3(0, 0, 1));
							const glm::dvec3& touch_point_desired_rotate_dir = glm::normalize(glm::cross(dir, glm::dvec3(0, 0, 1)));
							const glm::dvec3& speed_include_rotate = rb.velocity + matrix::Multiply(pod->GetMatrixY(), touch_point_desired_rotate_dir) * track->GetTrackSpeed();
							const glm::dvec3& hori_speed_vec = glm::dot(hori_speed_dir, speed_include_rotate) * hori_speed_dir;
							const double slip_len = glm::length(hori_speed_vec);
							if (slip_len > 1e-12) {
								glm::dvec3 friction_dv = -(hori_speed_vec / slip_len) * dv * friction_coe;
								if (glm::length(friction_dv) > slip_len)friction_dv = -hori_speed_vec;
								rb.velocity += friction_dv;
								back_to_track_dv += glm::dot(matrix::Multiply(matrix::Inverse(pod->GetMatrixY()), friction_dv), touch_point_desired_rotate_dir);
							}
						}
					}
				}
			}
		}
		double Gear::GetBackToTrackDv() const {
			return back_to_track_dv;
		}
		void Gear::UpdatePosition(const double secs) {
			Rotate(secs * track->GetTrackSpeed());
			RotateYAlongWithPod();
			collided = NULL;
			rb.UpdatePosition(secs);
			on_ground_countdown -= secs;
			InverseVelocityIfCollideWithBlocks();
		}
		void Gear::PrepareRender() {
			SetTransform(matrix::TranslateD(rb.position) * pod->GetMatrixY() * matrix::RotateD(glm::dvec3(0, 0, -1), rb.theta));
		}
		glm::dvec3 Gear::GetReactForce()const {
			const glm::dvec3 on_pod_velocity = pod->GetRigidBody()->GetVelocityAt(matrix::Multiply(pod->GetMatrixY(), relative_position));
			const glm::dvec3&
				elastic_force = suspension_hardness * (GetPosition() - GetDefaultPosition()),
				damp_force = -0.5 * (on_pod_velocity - rb.velocity);
			return elastic_force + damp_force;
		}
		glm::dvec3 Gear::GetDefaultPosition()const {
			return  matrix::Multiply(pod->GetMatrixT() * pod->GetMatrixZ() * pod->GetMatrixY(), relative_position);
		}
		glm::dvec3 Gear::GetPosition()const {
			return rb.position;
		}
		std::vector<Triangle> Gear::GetTriangles(const double radius)const {
			const int n = 10;
			std::vector<glm::dvec3> positions;
			for (int i = 0; i < n; i++) positions.push_back(glm::dvec3(radius * std::cos(2 * PI * i / n), radius * std::sin(2 * PI * i / n), 0));
			Material mtl;
			mtl.diffuse *= 0.7f;
			mtl.ambient = mtl.diffuse * 0.5f;
			mtl.alpha = 1;
			const int mtl_id = Material::GetMaterialId("pod_track_gear", mtl);
			std::vector<Triangle>ret;
			for (int i = 2; i < n; i++)if (i != 5) {
				ret.push_back(Triangle(glm::mat3(positions[0], positions[i - 1LL], positions[i]), mtl_id));
				ret.push_back(Triangle(glm::mat3(positions[i], positions[i - 1LL], positions[0]), mtl_id));
			}
			return ret;
		}
		Gear::Gear(const glm::dvec3& relative_position, const double radius, const double suspension_hardness, const double mass, PodInterface* pod, Track* track) :
			relative_position(relative_position),
			radius(radius),
			suspension_hardness(suspension_hardness),
			mass(mass),
			pod(pod),
			track(track),
			pre_matrix_y(pod->GetMatrixY()),
			VisibleObject(GetTriangles(radius)) {
			rb = RigidBody();
			rb.mass = mass;
			rb.position = GetDefaultPosition();
			SetTransform(matrix::TranslateD(relative_position));
		}
	}
}
