#pragma once
#include<common/visible_object.hpp>
#include<common/pod/pod_interface.hpp>
#include<common/pod/pod_tracks_gear.hpp>
#include<common/pod/pod_tracks_tooth.hpp>
#include<common/matrix_d.hpp>
#include<common/control.hpp>
#include<common/block/blocks.hpp>
#include<cmath>
#include<vector>

namespace pod {
	namespace tracks {
		class Track :public VisibleObject {
		private:
			PodInterface* pod;
			std::vector<Gear*> gears, ground_gears;
			Gear* front_gear;
			std::vector<Tooth*>teeth;
			double track_cycle_speed = 1;
			double track_cycle_position = 0;
			void UpdateTrackSpeed(const double secs);
			glm::dvec3 GetGearToSubchainVector(Gear* a, Gear* b)const;
			double GetChainLength(const std::vector<Gear*>& chain)const;
			glm::vec3 GetToothPosition(const std::vector<Gear*>& chain, const double ratio);
		public:
			glm::dvec3 GetTotalReactForce()const;
			bool IsOnGround()const;
			bool IsAnyGearOnGround()const;
			double GetTrackSpeed()const;
			void UpdateVelocity(const double secs)override;
			void UpdatePosition(const double secs)override;
			void PrepareRender()override;
			block::Block* CollideFront()const;
			void ApplyTranslate(const glm::dvec3& offset);
			Track(PodInterface* pod, const glm::dvec3& offset);
		};
	}
}
