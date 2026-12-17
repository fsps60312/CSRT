#pragma once
#include<common/visible_object.hpp>
#include<vector>

namespace effects {
	class FumesParent :public VisibleObject {
	public:
		std::vector<VisibleObject*>to_erase;
		void Update(const double secs)override;
	};
}
