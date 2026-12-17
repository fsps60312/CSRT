#include<common/pod/pod_tracks.hpp>
namespace pod {
	void PodTracks::ApplyTranslate(const glm::dvec3& offset) {
		left_track->ApplyTranslate(offset);
		rigt_track->ApplyTranslate(offset);
	}
	block::Block* PodTracks::CollideFront()const {
		block::Block* l = left_track->CollideFront(), * r = rigt_track->CollideFront();
		return l == r ? r : NULL;
	}
	glm::dvec3 PodTracks::GetTotalReactForce()const {
		return left_track->GetTotalReactForce() + rigt_track->GetTotalReactForce();
	}
	bool PodTracks::IsOnGround()const {
		return left_track->IsOnGround() && rigt_track->IsOnGround();
	}
	PodTracks::PodTracks(PodInterface* pod, const glm::dvec3& offset) {
		const double gap = 2.5 + 1;
		left_track = new tracks::Track(pod, offset + glm::dvec3(0, 0, -gap / 2));
		rigt_track = new tracks::Track(pod, offset + glm::dvec3(0, 0, gap / 2));
		//leftTrack.Transform = leftTrack.OriginTransform = MyLib.Transform(leftTrack).TranslatePrepend(new Vector3D(0, 0, -gap / 2)).Value;
		//rigtTrack.Transform = rigtTrack.OriginTransform = MyLib.Transform(rigtTrack).TranslatePrepend(new Vector3D(0, 0, gap / 2)).Value;
		children.insert(left_track);
		children.insert(rigt_track);
	}
}
