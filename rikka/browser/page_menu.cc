#include "rikka/browser/page_menu.h"

#include <string>
#include <utility>

#include "base/functional/bind.h"
#include "base/no_destructor.h"
#include "base/strings/utf_string_conversions.h"
#include "chrome/app/chrome_command_ids.h"
#include "chrome/browser/extensions/context_menu_matcher.h"
#include "components/renderer_context_menu/render_view_context_menu_base.h"
#include "content/public/browser/context_menu_params.h"
#include "content/public/browser/web_contents.h"
#include "content/public/browser/web_contents_observer.h"
#include "rikka/browser/host_requests.h"
#include "rikka/browser/images.h"
#include "rikka/browser/tab_page.h"
#include "third_party/blink/public/mojom/context_menu/context_menu.mojom.h"
#include "ui/aura/window.h"
#include "ui/aura/window_tree_host.h"
#include "ui/base/models/image_model.h"
#include "ui/base/models/menu_model.h"
#include "ui/gfx/geometry/point_f.h"
#include "ui/gfx/image/image.h"
#include "ui/gfx/image/image_skia.h"
#include "ui/gfx/text_utils.h"
#include "ui/menus/simple_menu_model.h"

namespace rikka {

namespace {

engine::MenuRequest::Media ToMessage(blink::mojom::ContextMenuDataMediaType type) {
  using Type = blink::mojom::ContextMenuDataMediaType;
  switch (type) {
    case Type::kNone:
      return engine::MenuRequest::MEDIA_NONE;
    case Type::kImage:
      return engine::MenuRequest::MEDIA_IMAGE;
    case Type::kVideo:
      return engine::MenuRequest::MEDIA_VIDEO;
    case Type::kAudio:
      return engine::MenuRequest::MEDIA_AUDIO;
    case Type::kCanvas:
      return engine::MenuRequest::MEDIA_CANVAS;
    case Type::kFile:
      return engine::MenuRequest::MEDIA_FILE;
    case Type::kPlugin:
      return engine::MenuRequest::MEDIA_PLUGIN;
  }
}

engine::MenuRequest::Item::Kind ToMessage(ui::MenuModel::ItemType type) {
  using Item = engine::MenuRequest::Item;
  switch (type) {
    case ui::MenuModel::TYPE_COMMAND:
    case ui::MenuModel::TYPE_HIGHLIGHTED:
      return Item::KIND_COMMAND;
    case ui::MenuModel::TYPE_CHECK:
      return Item::KIND_CHECK;
    case ui::MenuModel::TYPE_RADIO:
      return Item::KIND_RADIO;
    case ui::MenuModel::TYPE_SEPARATOR:
      return Item::KIND_SEPARATOR;
    case ui::MenuModel::TYPE_SUBMENU:
    case ui::MenuModel::TYPE_ACTIONABLE_SUBMENU:
      return Item::KIND_SUBMENU;
    case ui::MenuModel::TYPE_TITLE:
      return Item::KIND_TITLE;
    case ui::MenuModel::TYPE_BUTTON_ITEM:
      return Item::KIND_UNSPECIFIED;
  }
}

bool IsForeign(int command) {
  return extensions::ContextMenuMatcher::IsExtensionsCustomCommandId(command) ||
         RenderViewContextMenuBase::IsContentCustomCommandId(command);
}

engine::MenuRequest::Item::Role RoleOf(int command) {
  using Item = engine::MenuRequest::Item;
  if (command >= IDC_SPELLCHECK_SUGGESTION_0 && command < IDC_SPELLCHECK_LANGUAGES_FIRST) {
    return Item::ROLE_SUGGESTION;
  }
  switch (command) {
    case IDC_SPELLCHECK_ADD_TO_DICTIONARY:
      return Item::ROLE_ADD_TO_DICTIONARY;
    case IDC_CONTENT_CONTEXT_SAVELINKAS:
      return Item::ROLE_SAVE_LINK;
    case IDC_CONTENT_CONTEXT_SAVEIMAGEAS:
      return Item::ROLE_SAVE_IMAGE;
    case IDC_CONTENT_CONTEXT_COPYIMAGE:
      return Item::ROLE_COPY_IMAGE;
    case IDC_CONTENT_CONTEXT_SAVEAVAS:
      return Item::ROLE_SAVE_MEDIA;
    case IDC_CONTENT_CONTEXT_PICTUREINPICTURE:
      return Item::ROLE_PICTURE_IN_PICTURE;
    case IDC_CONTENT_CONTEXT_LOOP:
      return Item::ROLE_LOOP;
    case IDC_CONTENT_CONTEXT_CONTROLS:
      return Item::ROLE_CONTROLS;
    case IDC_CONTENT_CONTEXT_COPYLINKTOTEXT:
      return Item::ROLE_COPY_LINK_TO_TEXT;
    case IDC_CONTENT_CONTEXT_RELOADFRAME:
      return Item::ROLE_RELOAD_FRAME;
    case IDC_CONTENT_CONTEXT_INSPECTELEMENT:
      return Item::ROLE_INSPECT;
    default:
      return Item::ROLE_NONE;
  }
}

template <typename Items>
void AddItems(const ui::MenuModel& model, Items* items) {
  for (size_t i = 0; i < model.GetItemCount(); ++i) {
    const engine::MenuRequest::Item::Kind kind = ToMessage(model.GetTypeAt(i));
    if (!model.IsVisibleAt(i) || kind == engine::MenuRequest::Item::KIND_UNSPECIFIED) {
      continue;
    }
    engine::MenuRequest::Item* item = items->Add();
    item->set_kind(kind);
    if (kind == engine::MenuRequest::Item::KIND_SEPARATOR) {
      continue;
    }
    const std::u16string label = model.GetLabelAt(i);
    item->set_command(model.GetCommandIdAt(i));
    item->set_label(base::UTF16ToUTF8(model.MayHaveMnemonicsAt(i) ? gfx::RemoveAccelerator(label)
                                                                  : label));
    item->set_enabled(model.IsEnabledAt(i));
    item->set_checked(model.IsItemCheckedAt(i));
    item->set_foreign(IsForeign(item->command()));
    item->set_role(RoleOf(item->command()));
    if (const ui::ImageModel icon = model.GetIconAt(i); icon.IsImage()) {
      item->set_icon(EncodeImage(icon.GetImage().AsImageSkia()));
    }
    if (const ui::MenuModel* submenu = model.GetSubmenuModelAt(i)) {
      AddItems(*submenu, item->mutable_items());
    }
  }
}

// The one menu that is open.
class PageMenu : public content::WebContentsObserver {
 public:
  static void Show(std::unique_ptr<RenderViewContextMenuBase> menu) {
    Open() = std::make_unique<PageMenu>(std::move(menu));
  }

  explicit PageMenu(std::unique_ptr<RenderViewContextMenuBase> menu)
      : WebContentsObserver(menu->GetWebContents()), menu_(std::move(menu)) {
    menu_->OnMenuWillShow(&model());
    request_ = HostRequest(web_contents(), Describe(),
                           base::BindOnce(&PageMenu::OnAnswer, base::Unretained(this)));
  }

  // content::WebContentsObserver:
  void WebContentsDestroyed() override { Open().reset(); }

 private:
  static std::unique_ptr<PageMenu>& Open() {
    static base::NoDestructor<std::unique_ptr<PageMenu>> open;
    return *open;
  }

  // Chromium tells the menu apart from its submenus by the model's address.
  ui::SimpleMenuModel& model() { return const_cast<ui::SimpleMenuModel&>(menu_->menu_model()); }

  engine::Request Describe() const {
    const content::ContextMenuParams& params = menu_->params();
    aura::Window* window = web_contents()->GetNativeView();
    aura::WindowTreeHost* view = window->GetHost();
    gfx::PointF position(static_cast<float>(params.x), static_cast<float>(params.y));
    aura::Window::ConvertPointToTarget(window, window->GetRootWindow(), &position);
    position.Scale(view->device_scale_factor());

    engine::Request question;
    engine::MenuRequest* request = question.mutable_menu();
    request->set_view(static_cast<uint32_t>(view->GetAcceleratedWidget()));
    request->mutable_position()->set_x(position.x());
    request->mutable_position()->set_y(position.y());
    request->set_media(ToMessage(params.media_type));
    request->set_link_url(params.link_url.possibly_invalid_spec());
    request->set_link_text(base::UTF16ToUTF8(params.link_text));
    request->set_source_url(params.src_url.possibly_invalid_spec());
    request->set_selection(base::UTF16ToUTF8(params.selection_text));
    request->set_editable(params.is_editable);
    request->set_frame_url(params.frame_url.possibly_invalid_spec());
    AddItems(menu_->menu_model(), request->mutable_items());
    return question;
  }

  void OnAnswer(const engine::Answer& answer) {
    // The command may close the page.
    std::unique_ptr<PageMenu> closing = std::move(Open());
    if (answer.has_menu()) {
      menu_->ExecuteCommand(answer.menu().command(), /*event_flags=*/0);
    }
    if (web_contents()) {
      menu_->MenuClosed(&model());
    }
  }

  std::unique_ptr<RenderViewContextMenuBase> menu_;
  HostRequest request_;
};

}  // namespace

bool ShowPageMenu(std::unique_ptr<RenderViewContextMenuBase>& menu) {
  if (!TabPage::Showing(menu->GetWebContents())) {
    return false;
  }
  PageMenu::Show(std::move(menu));
  return true;
}

}  // namespace rikka
