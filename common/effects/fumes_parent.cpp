#include<common/effects/fumes_parent.hpp>
namespace effects {
	void FumesParent::Update(const double secs) {
		for (VisibleObject* ch : children)ch->Update(secs);
		for (VisibleObject* ch : to_erase)VisibleObject::Delete(ch), children.erase(ch);
		to_erase.clear();
	}
}
