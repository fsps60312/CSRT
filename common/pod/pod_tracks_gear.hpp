#pragma once
#include<common/visible_object.hpp>
#include<common/pod/pod_interface.hpp>
#include<common/matrix_d.hpp>
#include<common/control.hpp>
#include<common/rigid_body.hpp>
#include<common/block/blocks.hpp>
#include<cmath>
#include<vector>

namespace pod {
	namespace tracks {
		class Track;

		class Gear :public VisibleObject {
		private:
			PodInterface* pod;
			Track* track;
			RigidBody rb;
			glm::dmat4 pre_matrix_y = matrix::IdentityD(), pre_matrix_z = matrix::IdentityD();
			const glm::dvec3 relative_position;
			double on_ground_countdown = 0;
			double back_to_track_dv = 0;
			std::vector<Triangle>GetTriangles(const double radius)const;
			void RotateYAlongWithPod();
			void ApplyReactForceWithPod();
			void InverseVelocityIfCollideWithBlocks();
			bool IsRigidBodyMoveTooMuch(const double secs)const;
			void MoveGearBackToTouchSurface(const glm::dvec3& dir);
			void AdvanceRigidBody(const double secs);
			void Rotate(const double len);
			block::Block* collided;
		public:
			const double radius;
			const double suspension_hardness;
			const double mass;
			block::Block* GetCollided()const;
			bool IsOnGround()const;
			glm::dvec3 GetPosition()const;
			glm::dvec3 GetDefaultPosition()const;
			glm::dvec3 GetReactForce()const;
			double GetBackToTrackDv() const;
			void ApplyTranslate(const glm::dvec3& offset);
			void PrepareForRound()override;
			void Update(const double secs)override;
			void Advance(const double secs)override;
			Gear(const glm::dvec3& relative_position, const double radius, const double suspension_hardness, const double mass, PodInterface* pod, Track* track);
		};
	}
}
