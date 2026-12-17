#pragma once
#include<common/visible_object.hpp>
#include<vector>

namespace effects {
	class GravelsParent :public VisibleObject {
	public:
		std::vector<VisibleObject*>to_erase;
		void UpdatePosition(const double secs)override;
	};
}
