#pragma once
#include<common/visible_object.hpp>
#include<common/pod/pod_interface.hpp>
#include<common/pod/pod_tracks_track.hpp>
#include<common/block/blocks.hpp>

namespace pod {
	class PodTracks :public VisibleObject {
	private:
		tracks::Track* left_track, * rigt_track;
	public:
		bool IsOnGround()const;
		glm::dvec3 GetTotalReactForce()const;
		block::Block* CollideFront()const;
		void ApplyTranslate(const glm::dvec3& offset);
		PodTracks(PodInterface* pod, const glm::dvec3& offset);
	};
}
