#ifndef RIKKA_BROWSER_COMPONENTS_H_
#define RIKKA_BROWSER_COMPONENTS_H_

namespace component_updater {
class ComponentUpdateService;
}  // namespace component_updater

namespace rikka {

// Registers what pages and their safety need, and leaves out what only serves Chrome's own features.
void RegisterComponents(component_updater::ComponentUpdateService* updater);

}  // namespace rikka

#endif  // RIKKA_BROWSER_COMPONENTS_H_
