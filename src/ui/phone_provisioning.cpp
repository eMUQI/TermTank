#include "phone_provisioning.h"

#include <array>
#include <cstdio>

#include "layout/phone_layout.h"

#ifdef ESP_PLATFORM
#include "board_profiles.h"
#include "core/features.h"
#endif

namespace tt {
namespace {

#ifdef ESP_PLATFORM
constexpr bool use_standalone_qr = features_for(active_board_profile, {}).standalone_qr;
#endif

constexpr uint16_t paper = 0xffff;
constexpr uint16_t ink = 0x0842;
constexpr uint16_t warning = 0xf62a;
constexpr uint16_t error = 0xfbd0;

void draw_qr(Canvas& canvas, PixelRect area, const ProvisionQr& qr, int module, int quiet_zone = 2)
{
    const int size = (qr.size + 2 * quiet_zone) * module;
    const int left = center_x(area) - size / 2;
    const int top = center_y(area) - size / 2;
    canvas.rect({left, top, size, size}, paper);
    for (int y = 0; y < qr.size; ++y) {
        int x = 0;
        while (x < qr.size) {
            if (!qr.dark(x, y)) {
                ++x;
                continue;
            }
            const int start = x++;
            while (x < qr.size && qr.dark(x, y)) {
                ++x;
            }
            canvas.rect({left + (start + quiet_zone) * module, top + (y + quiet_zone) * module, (x - start) * module, module}, ink);
        }
    }
}

void check_mark(Canvas& canvas, Pixels middle, uint16_t color)
{
    const Pixels knee{middle.x - 2, middle.y + 4};
    canvas.line({middle.x - 6, middle.y}, knee, color);
    canvas.line(knee, {middle.x + 5, middle.y - 4}, color);
}

void progress_bar(Canvas& canvas, PixelRect area, int elapsed, const ThemePalette& theme)
{
    canvas.round_rect(area, 3, theme.menu_card_bg);
    area.w = area.w * std::clamp(elapsed, 0, 30) / 30;
    canvas.round_rect(area, 3, theme.menu_card_active);
}

enum class StandalonePhonePage { Code, Details, Connecting, Connected, Failed, TimedOut };

StandalonePhonePage standalone_page(ProvisionState state, ProvisionPage page)
{
    switch (state) {
    case ProvisionState::Connecting: return StandalonePhonePage::Connecting;
    case ProvisionState::Connected: return StandalonePhonePage::Connected;
    case ProvisionState::TimedOut: return StandalonePhonePage::TimedOut;
    case ProvisionState::Failed:
        if (page == ProvisionPage::Code) {
            return StandalonePhonePage::Failed;
        }
        break;
    default:
        break;
    }
    return page == ProvisionPage::Details ? StandalonePhonePage::Details : StandalonePhonePage::Code;
}

bool code_available(const ProvisionView& view)
{
    return view.qr.size && view.state != ProvisionState::Closing;
}

void draw_standalone(Canvas& canvas, const layout::StandalonePhoneLayout& box, const ThemePalette& theme,
                     std::optional<Pixels> pressed, const ProvisionView& view, ProvisionPage page)
{
    using enum StandalonePhonePage;
    const auto screen = standalone_page(view.state, page);
    const ControlPainter paint{&canvas, theme, FontFace::UiSmall, pressed};
    const auto text = theme.hud_text;
    const auto accent = theme.menu_card_active;
    const auto muted = mix565(theme.hud_muted, text, 155);
    const auto button = [&](ControlGeometry geometry, const char* id, const char* label,
                            bool active = false, bool enabled = true) {
#ifdef ESP_PLATFORM
        static_cast<void>(id);
#else
        describe_control({id, label, geometry, true, enabled});
#endif
        auto painter = paint;
        if (!enabled) {
            painter.pressed.reset();
        }
        painter.button(geometry.draw.area, label, active, !enabled, geometry.draw.radius);
    };
    const auto line = [&](PixelRect area, int index, int count, std::string_view label, uint16_t color,
                          bool left = false) {
        const int height = area.h / count;
        const PixelRect row{area.x, area.y + index * height, area.w, height};
        label = fitting_prefix(label, row.w, paint.font);
        if (left) {
            paint.label_left(row, label, color);
        } else {
            paint.label(row, label, color);
        }
    };

    canvas.full_view();
    canvas.clear(theme.menu_bg);
    button(box.back(screen == Code), "phone.back", screen == Code ? "结束配网" : "‹ 返回");
    if (screen == Code) {
        constexpr int quiet_zone = 4;
        const auto area = box.qr_area(view.qr.size);
        const int modules = view.qr.size + 2 * quiet_zone;
        const int module = std::min(area.w, area.h) / modules;
        if (code_available(view) && module > 0) {
            draw_qr(canvas, area, view.qr, module, quiet_zone);
#ifndef ESP_PLATFORM
            const int size = modules * module;
            const PixelRect code{center_x(area) - size / 2, center_y(area) - size / 2, size, size};
            describe_control({"phone.qr_code", view.joined ? kProvisionUrl : "Wi-Fi",
                              {{code, 0}, {code, 0}, {}}, true, false, true});
#endif
        } else {
            paint.label(box.content(), view.state == ProvisionState::Closing ? "正在关闭热点" : "正在开启热点…", accent);
        }
        const auto details = box.details();
        const auto step = view.joined ? "2 打开网页" : "1 扫码入网";
        if (code_available(view)) {
#ifndef ESP_PLATFORM
            describe_control({"phone.details", step, details, true, true});
#endif
            const auto area = details.draw.area;
            const bool down = pressed && details.contains(*pressed);
            paint.box(area, true, down, details.draw.radius);
            paint.label({area.x, area.y + 6, area.w, 24}, step, down ? theme.menu_bg : accent);
            paint.label({area.x, area.y + 30, area.w, 24}, "查看详情 ›", down ? theme.menu_bg : text);
        } else {
            button(details, "phone.details", "请稍候", false, false);
        }
        return;
    }

    button(box.close(), "phone.close", "×");
    const auto content = box.content();
    switch (screen) {
    case Details: {
        paint.label(box.title(), view.joined ? "打开配网页" : "加入热点", accent);
        const auto details = box.details_text();
        char info[48];
        if (view.joined) {
            line(details, 0, 4, "手机已连接热点", accent);
            line(details, 1, 4, "未弹出网页请打开", text);
            line(details, 2, 4, "192.168.4.1", accent);
        } else {
            std::snprintf(info, sizeof(info), "热点  %s", view.hotspot.data());
            line(details, 0, 4, info, text);
            std::snprintf(info, sizeof(info), "密码  %s", view.password.data());
            line(details, 1, 4, info, text);
            line(details, 2, 4, "加入后选 2.4 GHz Wi-Fi", muted);
        }
        std::snprintf(info, sizeof(info), "%02d:%02d 后关闭热点", view.remaining / 60, view.remaining % 60);
        line(details, 3, 4, info, muted);
        button(box.show_code(), "phone.qr", "显示二维码", true);
        button(box.finish(), "phone.action", "结束配网");
        break;
    }
    case Connecting:
        paint.label(box.title(), "正在连接", accent);
        line(content, 0, 2, view.target.data(), text);
        line(content, 1, 2, view.associated ? "正在获取地址…" : "正在验证网络密码…", muted);
        button(box.action(), "phone.action", "取消连接", true);
        break;
    case Connected:
        paint.label(box.title(), "连接成功", accent);
        line(content, 0, 3, view.target.data(), text);
        line(content, 1, 3, "termtank.local/console/", accent);
        line(content, 2, 3, "手机请切回原来的网络", muted);
        button(box.action(), "phone.action", "完成", true);
        break;
    case Failed:
        paint.label(box.title(), "连接失败", accent);
        line(content, 0, 2, view.target.data(), text);
        line(content, 1, 2, provisioning_failure_text(view.failure), error);
        button(box.action(), "phone.action", "重试", true);
        break;
    case TimedOut:
        paint.label(box.title(), "配网已结束", accent);
        paint.label(content, "等待时间已结束", muted);
        button(box.action(), "phone.restart", "重新开始", true);
        break;
    case Code:
        break;
    }
}

ProvisionNavigation standalone_action(const layout::StandalonePhoneLayout& box, Pixels start, Pixels end,
                                      const ProvisionView& view, ProvisionPage page)
{
    using enum StandalonePhonePage;
    using Navigation = ProvisionNavigation;
    const auto screen = standalone_page(view.state, page);
    const auto hit = [&](ControlGeometry geometry) { return geometry.contains(start) && geometry.contains(end); };
    const auto back = box.back(screen == Code);
    const int dx = end.x - start.x;
    const int dy = end.y - start.y;
    if (screen != Code && back.contains(start) && dy >= 40 && dy > std::abs(dx)) {
        return Navigation::CloseMenu;
    }
    if (dx * dx + dy * dy >= 24 * 24) {
        return Navigation::Stay;
    }
    if (hit(back)) {
        if (screen == Details) {
            return view.state == ProvisionState::Failed ? Navigation::Retry : Navigation::ShowCode;
        }
        return Navigation::NetworkList;
    }
    if (screen == Code) {
        return code_available(view) && hit(box.details()) ? Navigation::Details : Navigation::Stay;
    }
    if (hit(box.close())) {
        return Navigation::CloseMenu;
    }
    if (screen == Details) {
        if (hit(box.show_code())) {
            return view.state == ProvisionState::Failed ? Navigation::Retry : Navigation::ShowCode;
        }
        return hit(box.finish()) ? Navigation::NetworkList : Navigation::Stay;
    }
    if (!hit(box.action())) {
        return Navigation::Stay;
    }
    switch (screen) {
    case Connecting: return Navigation::CancelTrial;
    case Connected: return Navigation::NetworkList;
    case Failed: return Navigation::Retry;
    case TimedOut: return Navigation::Restart;
    default: return Navigation::Stay;
    }
}

}

void draw_phone_provisioning(Canvas& canvas, const BoardProfile& board, int w, int h, const ThemePalette& theme,
                             std::optional<Pixels> pressed, const ProvisionView& view, bool keyboard_available,
                             bool standalone_qr, ProvisionPage page)
{
#ifdef ESP_PLATFORM
    standalone_qr = use_standalone_qr;
#endif
    if (standalone_qr) {
        draw_standalone(canvas, {w, h}, theme, pressed, view, page);
        return;
    }
    const auto box = layout::phone(board, w, h);
    const auto& positions = box.positions;
    const auto at = [&](PixelRect position) { return box.area(position); };
    const FontFace font = board.ui.compact ? FontFace::UiSmall : FontFace::UiLarge;
    const ControlPainter paint{&canvas, theme, font, pressed};
    const ControlPainter small{&canvas, theme, FontFace::UiCompact, pressed};
    const auto accent = theme.menu_card_active;
    const auto muted = mix565(theme.hud_muted, theme.hud_text, 140);
    const auto text = theme.hud_text;
    const bool connecting = view.state == ProvisionState::Connecting;
    const bool connected = view.state == ProvisionState::Connected;
    const bool result = connected || connecting;
    const bool failed = view.state == ProvisionState::Failed;
    const char* fallback = !keyboard_available ? "‹ 网络列表" :
                           box.wide || box.round ? "屏幕上选网络 ›" : "直接在屏幕上选网络 ›";
    const char* action = connecting ? "取消" : connected ? "完成" : fallback;
    const auto back = box.back(view.state);
    const auto close = box.close();
    const auto action_geometry = box.action(view.state);
    const auto button = [&](ControlGeometry geometry, const char* label, bool active = false) {
        small.button(geometry.draw.area, label, active, false, geometry.draw.radius);
    };
#ifndef ESP_PLATFORM
    if (control_inspection_active()) {
        describe_control({"phone.back", box.round ? "‹ 手机配网" : "‹ 返回", back});
        describe_control({"phone.close", "×", close});
        describe_control({"phone.action", action, action_geometry});
        if (view.state == ProvisionState::TimedOut) {
            describe_control({"phone.restart", "重新开启热点", box.restart()});
        }
    }
#endif
    char clock[48]{};
    char password[24]{};
    if (view.password[0]) {
        std::snprintf(password, sizeof(password), "密码 %s", view.password.data());
    }

    canvas.full_view();
    canvas.clear(theme.menu_bg);
    if (box.round) {
        const int diameter = std::min(w, h) - 4;
        canvas.round_outline({(w - diameter) / 2, (h - diameter) / 2, diameter, diameter}, diameter / 2,
                             mix565(theme.menu_bg, theme.hud_muted, 145));
        button(back, "‹ 手机配网", true);
    } else {
        button(back, "‹ 返回");
        const auto title = at(result ? positions.result_title : positions.title);
        if (box.wide) {
            small.label_left(title, "手机配网", accent);
        } else {
            paint.label(title, "手机配网", accent);
        }
    }
    button(close, "×");

    if (view.state == ProvisionState::TimedOut) {
        const std::string_view cause = view.reason == ProvisionExit::SessionLimit
            ? "已开启 30 分钟，热点已自动关闭" : "15 分钟没有操作，热点已自动关闭";
        const auto& timeout = positions.timeout;
        if (box.wide) {
            paint.label_left(at(timeout.heading), "热点已关闭", warning);
            small.label_left(at(timeout.reason), cause, text);
            small.label_left(at(timeout.hint), "重新开启后请扫新二维码", muted);
        } else {
            if (!box.round) {
                paint.box(at(positions.card));
            }
            paint.label(at(timeout.icon), "!", warning);
            paint.label(at(timeout.heading), "热点已关闭", text);
            small.label(at(timeout.reason), cause, text);
            small.label(at(timeout.hint), "重新开启后请扫新二维码", muted);
        }
        button(box.restart(), "重新开启热点", true);
        button(action_geometry, fallback);
        return;
    }

    if (result) {
        const auto& page = positions.result;
        const auto target = at(page.target);
        if (box.wide) {
            paint.label_left(at(page.heading), connected ? "已连上" : "正在连接", accent);
            paint.label_left(target, fitting_prefix(view.target.data(), target.w, font), text);
            if (connected) {
                const ControlPainter host{&canvas, theme, FontFace::UiLarge3x, pressed};
                host.label_left(at(page.address), "termtank.local", text);
                small.label_left(at(page.ip), view.ip.data(), muted);
            } else {
                small.label_left(at(page.steps[0]), view.associated
                    ? "1 收到密码  2 已连路由  3 获取地址" : "1 收到密码  2 正在连路由  3 获取地址", text);
                progress_bar(canvas, at(page.progress), view.elapsed, theme);
            }
            small.label_right(at(page.password), password, muted);
        } else {
            const auto card = at(page.card);
            const int card_radius = box.round ? 18 : 8;
            paint.box(card, false, false, card_radius);
            if (connected) {
                canvas.round_outline(card, card_radius, accent);
            }
            paint.label(at(page.heading), connected ? "已连上" : "手机发来的网络", accent);
            paint.label(target, fitting_prefix(view.target.data(), target.w, font), text);
            if (connected) {
                const ControlPainter host{&canvas, theme, FontFace::UiLarge3x, pressed};
                small.label(at(page.console), "网页控制台", muted);
                host.label(at(page.address), "termtank.local", text);
                small.label(at(page.ip), view.ip.data(), muted);
                small.label(at(page.switch_network), "手机连回这个 Wi-Fi 后打开", muted);
            } else {
                small.label(at(page.steps[0]), "1 收到网络名和密码", accent);
                small.label(at(page.steps[1]), view.associated ? "2 已连接路由器" : "2 正在连接路由器", accent);
                small.label(at(page.steps[2]), "3 获取地址", view.associated ? accent : muted);
                progress_bar(canvas, at(page.progress), view.elapsed, theme);
            }
            small.label(at(page.password), password, muted);
        }
        if (connecting) {
            std::snprintf(clock, sizeof(clock), "%d / 30 秒", view.elapsed);
        } else if (view.reason == ProvisionExit::Finished) {
            std::snprintf(clock, sizeof(clock), "热点已关闭");
        } else {
            std::snprintf(clock, sizeof(clock), "热点 %d 秒后关闭", view.remaining);
        }
        const auto status = at(page.countdown);
        if (box.wide) {
            small.label_left(status, clock, connecting ? muted : warning);
        } else {
            small.label(status, clock, connecting ? muted : warning);
        }
        button(action_geometry, action, connected);
        return;
    }

    if (!box.round && !box.wide) {
        paint.box(at(positions.card));
    }
    if (!view.qr.size || view.state == ProvisionState::Closing) {
        const auto message = at(positions.opening);
        paint.label(message, view.state == ProvisionState::Closing ? "正在关闭热点" : "正在扫描并开启热点", accent);
        button(action_geometry, fallback);
        return;
    }

    const auto qr = box.qr();
    draw_qr(canvas, qr, view.qr, view.joined && !box.wide ? 6 : 5);
    const auto name = at(positions.hotspot);
    small.box(name, view.joined);
    small.label(name, view.joined ? "192.168.4.1" : view.hotspot.data(), view.joined ? accent : text);
    const auto secret = at(positions.secret);
    small.label(secret, password, muted);

    const std::array<const char*, 3> steps{
        view.joined ? "已加入热点" : "扫码加入",
        "打开配网页",
        failed ? provisioning_failure_text(view.failure) : "在手机上选网络",
    };
    for (unsigned i = 0; i < steps.size(); ++i) {
        const bool selected = view.joined ? i == 1 : i == 0;
        const bool bad = failed && i == 2;
        if (box.wide || box.round) {
            const auto step = box.step(i);
            small.box(step, selected, false, 14);
            const std::string_view label = bad && view.failure == ProvisionFailure::NotFound ? "找不到网络" : steps[i];
            auto label_area = step;
            if (view.joined && i == 0) {
                check_mark(canvas, {step.x + 13, center_y(step)}, accent);
                label_area.x += 20;
                label_area.w -= 20;
            }
            small.label(label_area, fitting_prefix(label, label_area.w - 8, small.font), bad ? error : selected ? accent : text);
            continue;
        }
        const auto index = box.step(i);
        const char digit[]{static_cast<char>('1' + i), '\0'};
        canvas.round_rect(index, 15, selected ? accent : theme.menu_card_bg);
        if (view.joined && i == 0) {
            check_mark(canvas, {center_x(index), center_y(index)}, accent);
        } else {
            small.label(index, bad ? "!" : digit, selected ? theme.menu_bg : text);
        }
        const auto label = box.step_text(positions.step_label, i);
        small.label_left(label, fitting_prefix(steps[i], label.w, small.font), bad ? error : selected ? accent : text);
        const std::array<const char*, 3> help{
            view.joined ? "第 1 步已完成" : "相机扫码或手动输入密码",
            view.joined ? "没弹出就扫左边的码" : "没弹出就访问 192.168.4.1",
            failed ? "请在手机上重试" : "输完密码鱼缸自动连接",
        };
        const auto detail = box.step_text(positions.step_detail, i);
        small.label_left(detail, fitting_prefix(help[i], detail.w, small.font), muted);
    }

    const char* countdown = view.joined ? "%u 台手机 · %02d:%02d 后关闭" : "等待手机 · %02d:%02d 后关闭";
    if (view.joined) {
        std::snprintf(clock, sizeof(clock), countdown, view.phones, view.remaining / 60, view.remaining % 60);
    } else {
        std::snprintf(clock, sizeof(clock), countdown, view.remaining / 60, view.remaining % 60);
    }
    const auto status = at(positions.countdown);
    if (failed && !box.wide && !box.round) {
        const auto target = at(positions.failed_target);
        small.label_left(target, fitting_prefix(view.target.data(), target.w, small.font), error);
        small.label_right(at(positions.failed_countdown), clock, warning);
    } else {
        small.label(status, clock, warning);
    }
    if (failed && view.failure == ProvisionFailure::NotFound && (box.wide || box.round)) {
        const auto hint = at(positions.band_hint);
        small.label(hint, "仅支持 2.4 GHz", error);
    }
    button(action_geometry, fallback);
}

ProvisionNavigation phone_provisioning_action(const BoardProfile& board, int w, int h, Pixels start, Pixels end,
                                              const ProvisionView& view, bool standalone_qr, ProvisionPage page)
{
#ifdef ESP_PLATFORM
    standalone_qr = use_standalone_qr;
#endif
    if (standalone_qr) {
        return standalone_action({w, h}, start, end, view, page);
    }
    const auto state = view.state;
    const auto box = layout::phone(board, w, h);
    const int dx = end.x - start.x;
    const int dy = end.y - start.y;
    if (box.back(state).contains(start) && dy >= 40 && dy > std::abs(dx)) {
        return ProvisionNavigation::CloseMenu;
    }
    if (dx * dx + dy * dy >= 24 * 24) {
        return ProvisionNavigation::Stay;
    }
    const auto hit = [&](ControlGeometry geometry) {
        return geometry.contains(start) && geometry.contains(end);
    };
    if (hit(box.close())) {
        return ProvisionNavigation::CloseMenu;
    }
    if (hit(box.back(state))) {
        return ProvisionNavigation::NetworkList;
    }
    if (state == ProvisionState::TimedOut && hit(box.restart())) {
        return ProvisionNavigation::Restart;
    }
    if (hit(box.action(state))) {
        return state == ProvisionState::Connecting ? ProvisionNavigation::CancelTrial : ProvisionNavigation::NetworkList;
    }
    return ProvisionNavigation::Stay;
}

}
