#include <Geode/Geode.hpp>
#include "mod/exe_guard.hpp"

using namespace geode::prelude;

// Log the first menu hook separately from module loading.
#include <Geode/modify/MenuLayer.hpp>
class $modify(GDSolverMenuLayer, MenuLayer) {
    GDSOLVER_HOOK_GUARD()
	bool init() {
		if (!MenuLayer::init()) {
			return false;
		}
		log::info("gdsolver loaded: MenuLayer::init hook fired");
		return true;
	}
};

$execute {
	log::info("gdsolver: $execute ran (mod binary loaded)");
}
