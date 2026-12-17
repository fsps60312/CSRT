#include<common/pod/pod_propeller_bladeset.hpp>
#include<common/pod/pod_propeller.hpp>
namespace pod {
	namespace propeller {
		const std::map<BladeSet::Types, BladeSet::Description> BladeSet::descriptions = {
			{Types::Basic,Description(Blade::Types::BasicTriangle,3)}
		};
		BladeSet::Description::Description(const Blade::Types blade_type, const int count) :blade_type(blade_type), count(count) {}
		BladeSet::BladeSet(PodPropeller* propeller, const Types type, const double radius, const bool reversed, const double speed_ratio, const double theta_offset) :
			propeller(propeller), reversed(reversed), speed_ratio(speed_ratio), theta_offset(theta_offset) {
			const Description& description = descriptions.at(type);
			for (int i = 0; i < description.count; i++) {
				Blade* blade = new Blade(description.blade_type, radius, theta_offset + (2.0 * PI) * i / description.count, 20.0 / 180.0 * PI, reversed);
				blades.push_back(blade);
				children.insert(blade);
			}
		}
		void BladeSet::UpdatePosition(const double secs) {
			theta += (reversed ? -1 : 1) * secs * speed_ratio * 5 * propeller->GetOmegaForBladeSets();
			theta = std::fmod(theta, 2.0 * PI);
		}
		void BladeSet::PrepareRender() {
			SetTransform(matrix::TranslateD(glm::dvec3(0, 0, height)) * matrix::RotateD(glm::dvec3(0, 0, 1), theta));
		}
		void BladeSet::SetHeight(const double height) {
			this->height = height;
		}
		void BladeSet::SetFoldState(const double fold_state) {
			for (Blade* v : blades)v->SetFoldAngle(PI / 2 * fold_state);
		}
	}
}
