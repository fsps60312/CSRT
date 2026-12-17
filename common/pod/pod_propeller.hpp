#pragma once
#include<common/visible_object.hpp>
#include<common/pod/pod_interface.hpp>
#include<common/pod/pod_propeller_bladeset.hpp>
#include<common/mylib.hpp>
#include<common/environment.hpp>
#include<cmath>
#include<map>
#include<vector>

namespace pod {
	class PodPropeller :public VisibleObject {
	public:
		class BladeSetDescription {
		public:
			const propeller::BladeSet::Types type;
			const double radius;
			const bool reversed;
			const double height;
			const double speed_ratio;
			const double theta_offset;
			BladeSetDescription(const propeller::BladeSet::Types type, const double radius, const bool reversed, const double height, const double speed_ratio = 1, const double theta_offset = 0);
		};
		class Description {
		public:
			const std::vector<BladeSetDescription>bladesets;
			Description(const std::vector<BladeSetDescription>& bladesets);
		};
	private:
		double omega = 0;
		double friction = 1;
		double moment_of_inertia = 1;
		double max_power = 50;
		double max_torque = 20;
		double folding_time = 0.5;
		double fold_state = 0;
		double height, max_height;
		std::vector<propeller::BladeSet*>bladesets;
		PodInterface* pod;
		const glm::dmat4 basic_transform;
		double GetAirFriction(const double air_speed);
		double GetDownwardSpeed();
	public:
		bool default_fold_state = false;
		enum class Types { Basic };
		const static std::map<Types, Description>descriptions;
		double GetOmegaForBladeSets();
		double GetLiftForce();
		void SetFoldState(const double fold_state);
		void UpdateVelocity(const double secs)override;
		void UpdatePosition(const double secs)override;
		void PrepareRender()override;
		PodPropeller(PodInterface* pod, const Types propeller_type, const glm::dmat4& basic_transform);
	};
}
