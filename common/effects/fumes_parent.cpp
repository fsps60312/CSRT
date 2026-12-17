#include<common/effects/fumes_parent.hpp>
namespace effects {
	void FumesParent::UpdatePosition(const double secs) {
		for (VisibleObject* ch : children)ch->UpdatePosition(secs);
		for (VisibleObject* ch : to_erase)VisibleObject::Delete(ch), children.erase(ch);
		to_erase.clear();
	}
}
