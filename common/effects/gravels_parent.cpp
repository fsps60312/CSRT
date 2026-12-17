#include<common/effects/gravels_parent.hpp>
namespace effects {
	void GravelsParent::Advance(const double secs) {
		for (VisibleObject* ch : children)ch->Advance(secs);
		for (VisibleObject* ch : to_erase)VisibleObject::Delete(ch), children.erase(ch);
		to_erase.clear();
	}
}
