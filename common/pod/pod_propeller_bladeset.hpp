#pragma once
#include<common/visible_object.hpp>
#include<common/pod/pod_propeller_blade.hpp>
#include<common/control.hpp>
#include<cmath>
#include<map>
#include<vector>

namespace pod {
	class PodPropeller;

	namespace propeller {
		class BladeSet :public VisibleObject {
		public:
			class Description {
			public:
				Blade::Types blade_type;
				int count;
				Description(const Blade::Types blade_type, const int count);
			};
		private:
			std::vector<Blade*>blades;
			PodPropeller* propeller;
			double theta = 0;
		public:
			bool reversed = false;
			double speed_ratio = 1;
			double theta_offset = 0;
			double height = 0;
			void SetFoldState(const double fold_state);
			void SetHeight(const double height);
			enum class Types { Basic };
			const static std::map<Types, Description>descriptions;
			void UpdatePosition(const double secs)override;
			void PrepareRender()override;
			BladeSet(PodPropeller* propeller, const Types type, const double radius, const bool reversed, const double speed_ratio, const double theta_offset);
		};
	}
}
