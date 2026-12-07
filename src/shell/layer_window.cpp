#include "silenwm/shell/layer_window.hpp"
#include "silenwm/common/config.hpp"
#include "silenwm/shell/theme.hpp"

#include "layer-shell-client.h"
#include "xdg-output-client.h"

#include <QCoreApplication>
#include <QDebug>
#include <QImage>
#include <QLineF>
#include <QPainter>
#include <QSocketNotifier>
#include <QTimer>
#include <QVariantAnimation>

#include <wayland-client.h>
#include <xkbcommon/xkbcommon.h>

#include <algorithm>
#include <cerrno>
#include <cstring>
#include <linux/input-event-codes.h>
#include <memory>
#include <optional>
#include <sys/mman.h>
#include <unistd.h>
#include <utility>
#include <vector>

namespace silenwm {

struct LayerWindow::Impl {
    struct Output {
        Impl& owner;
        uint32_t global;
        wl_output* proxy;
        QString name;
        QSize mode;
        int scale = 1;
        int transform = WL_OUTPUT_TRANSFORM_NORMAL;
        zxdg_output_v1* info = nullptr;
        QSize logicalSize;

        Output(Impl& owner, uint32_t global, wl_output* proxy) : owner(owner), global(global), proxy(proxy) {}

        ~Output() {
            if (info) zxdg_output_v1_destroy(info);
            if (wl_proxy_get_version(reinterpret_cast<wl_proxy*>(proxy)) >= WL_OUTPUT_RELEASE_SINCE_VERSION)
                wl_output_release(proxy);
            else
                wl_output_destroy(proxy);
        }
    };

    struct Buffer {
        Impl& owner;
        QSize pixels;
        wl_buffer* proxy = nullptr;
        void* mapping = MAP_FAILED;
        size_t bytes = 0;
        bool busy = false;

        Buffer(Impl& owner, QSize pixels) : owner(owner), pixels(pixels) {}

        ~Buffer() {
            if (proxy) wl_buffer_destroy(proxy);
            if (mapping != MAP_FAILED) munmap(mapping, bytes);
        }
    };

    Options options;
    Callbacks callbacks;
    wl_display* display = nullptr;
    wl_registry* registry = nullptr;
    wl_compositor* compositor = nullptr;
    wl_shm* shm = nullptr;
    wl_subcompositor* subcompositor = nullptr;
    wl_surface* tooltipSurface = nullptr;
    wl_subsurface* tooltip = nullptr;
    std::unique_ptr<Buffer> tooltipBuffer;
    zwlr_layer_shell_v1* shell = nullptr;
    zxdg_output_manager_v1* outputManager = nullptr;
    wl_surface* surface = nullptr;
    zwlr_layer_surface_v1* layer = nullptr;
    wl_seat* seat = nullptr;
    wl_pointer* pointer = nullptr;
    wl_keyboard* keyboard = nullptr;
    xkb_context* xkbContext = nullptr;
    xkb_state* xkbState = nullptr;
    Output* entered = nullptr;
    std::vector<std::unique_ptr<Output>> outputs;
    std::vector<std::unique_ptr<Buffer>> buffers;
    std::unique_ptr<QSocketNotifier> readNotifier, writeNotifier;
    QTimer repaint, repeat;
    QVariantAnimation fade;
    std::function<void()> afterFade;
    QSize logical;
    QSize requested;
    int preferredScale = 0;
    int repeatRate = 0;
    int repeatDelay = 0;
    std::optional<uint32_t> repeatingKey;
    QPointF position{-1, -1};
    std::optional<QPointF> pressed;
    uint32_t pressedButton = 0;
    bool closed = false;
    bool painted = false;
    bool leaving = false;
    qreal opacity = 1.;

    Impl(Options opts, Callbacks cb)
        : options(std::move(opts)), callbacks(std::move(cb)) {
        repaint.setSingleShot(true);
        QObject::connect(&repaint, &QTimer::timeout, &repaint, [this] { paint(); });
        QObject::connect(&repeat, &QTimer::timeout, &repeat, [this] {
            if (repeatingKey && repeatRate > 0) {
                repeat.setInterval(std::max(1, 1000 / repeatRate));
                sendKey(*repeatingKey);
            }
        });
        fade.setDuration(ShellMetrics::overlayDuration);
        fade.setEasingCurve(QEasingCurve::OutQuad);
        QObject::connect(&fade, &QVariantAnimation::valueChanged, &fade, [this](const QVariant& value) {
            opacity = value.toReal();
            redraw();
        });
        QObject::connect(&fade, &QVariantAnimation::finished, &fade, [this] {
            if (afterFade) QTimer::singleShot(0, &fade, std::exchange(afterFade, {}));
        });
    }

    ~Impl() {
        readNotifier.reset();
        writeNotifier.reset();
        clearTooltip();
        buffers.clear();
        if (layer) zwlr_layer_surface_v1_destroy(layer);
        if (surface) wl_surface_destroy(surface);
        releaseInput();
        if (seat) wl_seat_release(seat);
        outputs.clear();
        if (outputManager) zxdg_output_manager_v1_destroy(outputManager);
        if (shell) zwlr_layer_shell_v1_destroy(shell);
        if (shm) wl_shm_destroy(shm);
        if (subcompositor) wl_subcompositor_destroy(subcompositor);
        if (compositor) wl_compositor_destroy(compositor);
        if (registry) wl_registry_destroy(registry);
        if (display) wl_display_disconnect(display);
        if (xkbState) xkb_state_unref(xkbState);
        if (xkbContext) xkb_context_unref(xkbContext);
    }

    void releaseInput() {
        if (pointer) wl_pointer_release(pointer);
        if (keyboard) wl_keyboard_release(keyboard);
        pointer = nullptr;
        keyboard = nullptr;
    }

    void fail(const char* message) {
        if (closed) return;
        qWarning() << message;
        closed = true;
        if (readNotifier) readNotifier->setEnabled(false);
        if (writeNotifier) writeNotifier->setEnabled(false);
        repeat.stop();
        fade.stop();
        if (callbacks.dismissed) callbacks.dismissed();
        else QCoreApplication::exit(1);
    }

    void flush() {
        if (closed) return;
        const int result = wl_display_flush(display);
        if (result < 0 && errno != EAGAIN) {
            fail("Wayland connection lost");
        } else if (writeNotifier) {
            writeNotifier->setEnabled(result < 0);
        }
    }

    void redraw() {
        if (!closed && !repaint.isActive()) repaint.start(0);
    }

    void fadeOut(std::function<void()> finished) {
        if (leaving) return;
        leaving = true;
        repeat.stop();
        if (!options.fade || !painted || closed) {
            finished();
            return;
        }
        fade.stop();
        afterFade = std::move(finished);
        fade.setStartValue(opacity);
        fade.setEndValue(0.);
        fade.start();
    }

    void movePointer(QPointF next) {
        position = next;
        if (callbacks.pointerMoved) callbacks.pointerMoved(position);
        else redraw();
    }

    int scale() const {
        return preferredScale > 0 ? preferredScale : (entered ? entered->scale : 1);
    }

    void clearTooltip() {
        if (tooltip) wl_subsurface_destroy(tooltip);
        if (tooltipSurface) wl_surface_destroy(tooltipSurface);
        tooltip = nullptr;
        tooltipSurface = nullptr;
        tooltipBuffer.reset();
    }

    void showTooltip(QPoint origin, QSize size, const std::function<void(QPainter&)>& draw) {
        clearTooltip();
        if (closed || !subcompositor || !surface || size.isEmpty()) return;
        tooltipBuffer = createBuffer(size * scale(), true);
        if (!tooltipBuffer) return;

        tooltipSurface = wl_compositor_create_surface(compositor);
        tooltip = wl_subcompositor_get_subsurface(subcompositor, tooltipSurface, surface);
        wl_subsurface_set_desync(tooltip);
        wl_subsurface_set_position(tooltip, origin.x(), origin.y());
        auto* input = wl_compositor_create_region(compositor);
        wl_surface_set_input_region(tooltipSurface, input);
        wl_region_destroy(input);
        {
            QImage image(static_cast<uchar*>(tooltipBuffer->mapping), tooltipBuffer->pixels.width(),
                         tooltipBuffer->pixels.height(), tooltipBuffer->pixels.width() * 4,
                         QImage::Format_ARGB32_Premultiplied);
            image.setDevicePixelRatio(scale());
            image.fill(Qt::transparent);
            QPainter painter(&image);
            draw(painter);
        }
        wl_surface_set_buffer_scale(tooltipSurface, scale());
        wl_surface_attach(tooltipSurface, tooltipBuffer->proxy, 0, 0);
        wl_surface_damage_buffer(tooltipSurface, 0, 0, tooltipBuffer->pixels.width(),
                                 tooltipBuffer->pixels.height());
        wl_surface_commit(tooltipSurface);
        // Subsurface position is latched on the parent commit even when the child is desynchronized.
        wl_surface_commit(surface);
        flush();
    }

    QSize launcherSize(const Output* output) const {
        const auto size = outputSize(output);
        const auto desired = options.size.isEmpty() ? ShellMetrics::Launcher::preferredSize : options.size;
        return size.isEmpty() ? desired : desired.boundedTo(ShellMetrics::Launcher::fit(size));
    }

    QSize outputSize(const Output* output) const {
        if (!output) return {};
        if (!output->logicalSize.isEmpty()) return output->logicalSize;
        if (output->mode.isEmpty()) return {};
        const QSize pixels = output->transform % 2 == 0 ? output->mode : output->mode.transposed();
        return pixels / output->scale;
    }

    void resizeForOutput() {
        if (!layer || !entered) return;
        if (options.role == Role::Menu) {
            resize(options.size, 0);
            return;
        }
        if (options.role != Role::Launcher) return;
        resize(options.size, 0);
    }

    void resize(QSize size, int zone) {
        if (options.role == Role::Menu) {
            options.size = size;
            size = menuSize(entered);
        } else if (options.role == Role::Launcher) {
            options.size = size;
            size = launcherSize(entered);
        }
        if (!layer || closed || (size == requested && zone == options.zone)) return;
        requested = size;
        options.zone = zone;
        zwlr_layer_surface_v1_set_size(layer, size.width(), size.height());
        zwlr_layer_surface_v1_set_exclusive_zone(layer, zone);
        if (options.role == Role::Menu) applyMargins(entered);
        wl_surface_commit(surface);
        flush();
    }

    QSize menuSize(const Output* output) const {
        const auto size = outputSize(output);
        if (size.isEmpty()) return options.size;
        return options.size.boundedTo({std::max(1, size.width() - 2 * ShellMetrics::Dock::width),
                                      std::max(1, size.height() - PanelConfig::defaultHeight - 8)});
    }

    void applyMargins(const Output* output) {
        auto top = options.topMargin;
        auto side = options.sideMargin;
        const auto dimensions = outputSize(output);
        if (options.role == Role::Launcher) {
            top = dimensions.isEmpty() ? 24 : std::clamp(dimensions.height() / 10, 8,
                std::max(8, dimensions.height() - requested.height() - PanelConfig::defaultHeight - 8));
        }
        if (!dimensions.isEmpty() && (options.role == Role::Menu || options.role == Role::Tooltip)) {
            top = std::min(top, std::max(0, dimensions.height() - PanelConfig::defaultHeight - requested.height()));
            side = std::min(side, std::max(0, dimensions.width() - ShellMetrics::Dock::width - requested.width()));
        }
        const bool bottom = options.role == Role::Notification && options.edge == Qt::BottomEdge;
        zwlr_layer_surface_v1_set_margin(layer, bottom ? 0 : top, options.fromLeft ? 0 : side, bottom ? top : 0,
                                        options.fromLeft ? side : 0);
    }

    void attachOutputInfo(Output& output) {
        if (!outputManager) return;
        static constexpr zxdg_output_v1_listener listener{
            [](void*, zxdg_output_v1*, int32_t, int32_t) {},
            [](void* data, zxdg_output_v1*, int32_t width, int32_t height) {
                auto& output = *static_cast<Output*>(data);
                output.logicalSize = QSize(width, height);
                if (output.owner.entered == &output) {
                    output.owner.resizeForOutput();
                    output.owner.redraw();
                }
            },
            [](void*, zxdg_output_v1*) {},
            [](void* data, zxdg_output_v1*, const char* name) {
                auto& output = *static_cast<Output*>(data);
                if (output.name.isEmpty()) output.name = QString::fromUtf8(name);
            },
            [](void*, zxdg_output_v1*, const char*) {},
        };
        output.info = zxdg_output_manager_v1_get_xdg_output(outputManager, output.proxy);
        zxdg_output_v1_add_listener(output.info, &listener, &output);
    }

    bool start() {
        display = wl_display_connect(nullptr);
        if (!display) {
            qWarning() << "Cannot connect to Wayland. Check WAYLAND_DISPLAY.";
            return false;
        }
        registry = wl_display_get_registry(display);
        wl_registry_add_listener(registry, &registryListener, this);
        if (wl_display_roundtrip(display) < 0 || !compositor || !shm || !shell ||
            wl_display_roundtrip(display) < 0) {
            qWarning() << "Wayland compositor, shared memory or layer-shell is unavailable.";
            return false;
        }

        Output* target = nullptr;
        if (!options.output.isEmpty()) {
            for (const auto& output : outputs) {
                if (output->name == options.output) {
                    target = output.get();
                    break;
                }
            }
            if (!target) {
                qWarning() << "Wayland output not found" << options.output;
                return false;
            }
        }
        auto* known = target ? target : (outputs.empty() ? nullptr : outputs.front().get());
        surface = wl_compositor_create_surface(compositor);
        wl_surface_add_listener(surface, &surfaceListener, this);
        uint32_t level = ZWLR_LAYER_SHELL_V1_LAYER_TOP;
        uint32_t anchor = 0;
        int zone = 0;
        uint32_t interactivity = ZWLR_LAYER_SURFACE_V1_KEYBOARD_INTERACTIVITY_NONE;
        const char* name = "silen-panel";

        switch (options.role) {
        case Role::Panel: {
            const bool horizontal = options.edge == Qt::TopEdge || options.edge == Qt::BottomEdge;
            const int thickness = options.thickness > 0 ? options.thickness : PanelConfig::defaultHeight;
            requested = horizontal ? QSize(0, thickness) : QSize(thickness, 0);
            using enum Qt::Edge;
            switch (options.edge) {
            case TopEdge: anchor = ZWLR_LAYER_SURFACE_V1_ANCHOR_TOP; break;
            case BottomEdge: anchor = ZWLR_LAYER_SURFACE_V1_ANCHOR_BOTTOM; break;
            case LeftEdge: anchor = ZWLR_LAYER_SURFACE_V1_ANCHOR_LEFT; break;
            case RightEdge: anchor = ZWLR_LAYER_SURFACE_V1_ANCHOR_RIGHT; break;
            }
            anchor |= horizontal
                ? ZWLR_LAYER_SURFACE_V1_ANCHOR_LEFT | ZWLR_LAYER_SURFACE_V1_ANCHOR_RIGHT
                : ZWLR_LAYER_SURFACE_V1_ANCHOR_TOP | ZWLR_LAYER_SURFACE_V1_ANCHOR_BOTTOM;
            zone = thickness;
            break;
        }
        case Role::Launcher:
            level = ZWLR_LAYER_SHELL_V1_LAYER_OVERLAY;
            interactivity = ZWLR_LAYER_SURFACE_V1_KEYBOARD_INTERACTIVITY_EXCLUSIVE;
            name = "silen-launcher";
            anchor = ZWLR_LAYER_SURFACE_V1_ANCHOR_TOP;
            requested = launcherSize(known);
            break;
        case Role::Dock:
            level = options.zone > 0 ? ZWLR_LAYER_SHELL_V1_LAYER_BOTTOM : ZWLR_LAYER_SHELL_V1_LAYER_TOP;
            anchor = options.edge == Qt::RightEdge ? ZWLR_LAYER_SURFACE_V1_ANCHOR_RIGHT
                                                   : ZWLR_LAYER_SURFACE_V1_ANCHOR_LEFT;
            name = "silen-dock";
            requested = options.size;
            zone = options.zone;
            break;
        case Role::Background:
            level = ZWLR_LAYER_SHELL_V1_LAYER_BACKGROUND;
            anchor = ZWLR_LAYER_SURFACE_V1_ANCHOR_TOP | ZWLR_LAYER_SURFACE_V1_ANCHOR_BOTTOM |
                     ZWLR_LAYER_SURFACE_V1_ANCHOR_LEFT | ZWLR_LAYER_SURFACE_V1_ANCHOR_RIGHT;
            requested = {0, 0};
            zone = -1;
            name = "silen-wallpaper";
            break;
        case Role::Notification:
            level = ZWLR_LAYER_SHELL_V1_LAYER_OVERLAY;
            anchor = (options.edge == Qt::BottomEdge ? ZWLR_LAYER_SURFACE_V1_ANCHOR_BOTTOM : ZWLR_LAYER_SURFACE_V1_ANCHOR_TOP)
                | (options.fromLeft ? ZWLR_LAYER_SURFACE_V1_ANCHOR_LEFT : ZWLR_LAYER_SURFACE_V1_ANCHOR_RIGHT);
            name = "silen-notification";
            requested = menuSize(known);
            break;
        case Role::Identify:
            level = ZWLR_LAYER_SHELL_V1_LAYER_OVERLAY;
            name = "silen-identify";
            requested = options.size;
            break;
        case Role::Menu:
        case Role::Tooltip:
            level = ZWLR_LAYER_SHELL_V1_LAYER_OVERLAY;
            if (options.role == Role::Menu)
                interactivity = ZWLR_LAYER_SURFACE_V1_KEYBOARD_INTERACTIVITY_EXCLUSIVE;
            anchor = ZWLR_LAYER_SURFACE_V1_ANCHOR_TOP | (options.fromLeft
                ? ZWLR_LAYER_SURFACE_V1_ANCHOR_LEFT : ZWLR_LAYER_SURFACE_V1_ANCHOR_RIGHT);
            name = options.role == Role::Menu ? "silen-menu" : "silen-tooltip";
            requested = menuSize(known);
            break;
        }
        layer = zwlr_layer_shell_v1_get_layer_surface(shell, surface,
                                                     target ? target->proxy : nullptr, level, name);
        zwlr_layer_surface_v1_add_listener(layer, &layerListener, this);
        zwlr_layer_surface_v1_set_size(layer, requested.width(), requested.height());
        zwlr_layer_surface_v1_set_anchor(layer, anchor);
        applyMargins(known);
        zwlr_layer_surface_v1_set_exclusive_zone(layer, zone);
        zwlr_layer_surface_v1_set_keyboard_interactivity(layer, interactivity);
        if (options.role == Role::Tooltip || options.role == Role::Background ||
            options.role == Role::Notification || options.role == Role::Identify) {
            auto* input = wl_compositor_create_region(compositor);
            wl_surface_set_input_region(surface, input);
            wl_region_destroy(input);
        }
        wl_surface_commit(surface);

        const int fd = wl_display_get_fd(display);
        readNotifier = std::make_unique<QSocketNotifier>(fd, QSocketNotifier::Read);
        writeNotifier = std::make_unique<QSocketNotifier>(fd, QSocketNotifier::Write);
        QObject::connect(readNotifier.get(), &QSocketNotifier::activated, readNotifier.get(), [this] {
            if (wl_display_dispatch(display) < 0) fail("Wayland connection closed");
            else flush();
        });
        QObject::connect(writeNotifier.get(), &QSocketNotifier::activated, writeNotifier.get(),
                         [this] { flush(); });
        flush();
        return !closed;
    }

    Buffer* bufferFor(QSize pixels) {
        std::erase_if(buffers, [pixels](const auto& buffer) {
            return !buffer->busy && buffer->pixels != pixels;
        });
        int matching = 0;
        for (const auto& buffer : buffers) {
            if (buffer->pixels != pixels) continue;
            if (!buffer->busy) return buffer.get();
            ++matching;
        }
        if (matching >= 2 || buffers.size() >= 4) return nullptr;

        auto buffer = createBuffer(pixels, true);
        if (!buffer) return nullptr;
        wl_buffer_add_listener(buffer->proxy, &bufferListener, buffer.get());
        return buffers.emplace_back(std::move(buffer)).get();
    }

    std::unique_ptr<Buffer> createBuffer(QSize pixels, bool alpha = false) {
        auto buffer = std::make_unique<Buffer>(*this, pixels);
        const int stride = pixels.width() * 4;
        buffer->bytes = static_cast<size_t>(stride) * pixels.height();
        const int fd = memfd_create("silenwm-shell", MFD_CLOEXEC);
        if (fd < 0) {
            fail("Cannot allocate shared memory for layer-shell");
            return nullptr;
        }
        if (ftruncate(fd, static_cast<off_t>(buffer->bytes)) == 0) {
            buffer->mapping = mmap(nullptr, buffer->bytes, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
        }
        if (buffer->mapping == MAP_FAILED) {
            close(fd);
            fail("Cannot map shared memory for layer-shell");
            return nullptr;
        }
        auto* pool = wl_shm_create_pool(shm, fd, static_cast<int>(buffer->bytes));
        close(fd);
        buffer->proxy = wl_shm_pool_create_buffer(pool, 0, pixels.width(), pixels.height(),
                                                  stride, alpha ? WL_SHM_FORMAT_ARGB8888 : WL_SHM_FORMAT_XRGB8888);
        wl_shm_pool_destroy(pool);
        return buffer;
    }

    bool needsFrame = false;
    void paint() {
        if (closed || logical.isEmpty()) return;
        const int scale = this->scale();
        if (logical.width() > 16384 / scale || logical.height() > 16384 / scale ||
            static_cast<int64_t>(logical.width()) * logical.height() * scale * scale > 32 * 1024 * 1024) {
            fail("Layer surface size is too large");
            return;
        }
        const QSize pixels = logical * scale;
        auto* buffer = bufferFor(pixels);
        needsFrame = buffer == nullptr;
        if (!buffer) return;
        if (!painted && options.fade) {
            opacity = 0.;
            fade.setStartValue(0.);
            fade.setEndValue(1.);
            fade.start();
        }
        painted = true;
        QImage image(static_cast<uchar*>(buffer->mapping), pixels.width(), pixels.height(),
                     pixels.width() * 4, QImage::Format_ARGB32_Premultiplied);
        image.fill(Qt::transparent);
        image.setDevicePixelRatio(scale);
        QPainter painter(&image);
        painter.save();
        callbacks.paint(painter, logical);
        painter.restore();
        if (opacity < 1.) {
            painter.setCompositionMode(QPainter::CompositionMode_DestinationIn);
            QColor alpha(Qt::black);
            alpha.setAlphaF(opacity);
            painter.fillRect(QRect(QPoint(), logical), alpha);
        }
        painter.end();

        buffer->busy = true;
        wl_surface_set_buffer_scale(surface, scale);
        wl_surface_attach(surface, buffer->proxy, 0, 0);
        wl_surface_damage_buffer(surface, 0, 0, pixels.width(), pixels.height());
        wl_surface_commit(surface);
        flush();
    }

    void sendKey(uint32_t key) {
        if (!xkbState || !callbacks.key || leaving) return;
        const auto code = key + 8;
        const auto sym = xkb_state_key_get_one_sym(xkbState, code);
        char utf8[64]{};
        xkb_state_key_get_utf8(xkbState, code, utf8, sizeof(utf8));
        const bool ctrl = xkb_state_mod_name_is_active(xkbState, XKB_MOD_NAME_CTRL,
                                                      XKB_STATE_MODS_EFFECTIVE) > 0;
        callbacks.key(sym, QString::fromUtf8(utf8), ctrl);
    }

    static const wl_registry_listener registryListener;
    static const wl_output_listener outputListener;
    static const wl_surface_listener surfaceListener;
    static const zwlr_layer_surface_v1_listener layerListener;
    static const wl_buffer_listener bufferListener;
    static const wl_seat_listener seatListener;
    static const wl_pointer_listener pointerListener;
    static const wl_keyboard_listener keyboardListener;
};

const wl_registry_listener LayerWindow::Impl::registryListener{
    [](void* data, wl_registry* registry, uint32_t name, const char* interface, uint32_t version) {
        auto& self = *static_cast<Impl*>(data);
        if (strcmp(interface, wl_compositor_interface.name) == 0 && version >= 4) {
            self.compositor = static_cast<wl_compositor*>(
                wl_registry_bind(registry, name, &wl_compositor_interface, std::min(version, 6u)));
        } else if (strcmp(interface, wl_subcompositor_interface.name) == 0) {
            self.subcompositor = static_cast<wl_subcompositor*>(
                wl_registry_bind(registry, name, &wl_subcompositor_interface, 1));
        } else if (strcmp(interface, wl_shm_interface.name) == 0) {
            self.shm = static_cast<wl_shm*>(wl_registry_bind(registry, name, &wl_shm_interface, 1));
            static constexpr wl_shm_listener formats{[](void*, wl_shm*, uint32_t) {}};
            wl_shm_add_listener(self.shm, &formats, nullptr);
        } else if (strcmp(interface, zwlr_layer_shell_v1_interface.name) == 0) {
            self.shell = static_cast<zwlr_layer_shell_v1*>(
                wl_registry_bind(registry, name, &zwlr_layer_shell_v1_interface, std::min(version, 4u)));
        } else if (strcmp(interface, wl_output_interface.name) == 0) {
            auto* output = static_cast<wl_output*>(
                wl_registry_bind(registry, name, &wl_output_interface, std::min(version, 4u)));
            auto target = std::make_unique<Output>(self, name, output);
            wl_output_add_listener(output, &outputListener, target.get());
            self.attachOutputInfo(*target);
            self.outputs.push_back(std::move(target));
        } else if (strcmp(interface, zxdg_output_manager_v1_interface.name) == 0) {
            self.outputManager = static_cast<zxdg_output_manager_v1*>(
                wl_registry_bind(registry, name, &zxdg_output_manager_v1_interface, std::min(version, 3u)));
            for (const auto& output : self.outputs) self.attachOutputInfo(*output);
        } else if (!self.seat &&
                   strcmp(interface, wl_seat_interface.name) == 0 && version >= 5) {
            self.seat = static_cast<wl_seat*>(wl_registry_bind(registry, name, &wl_seat_interface, 5));
            wl_seat_add_listener(self.seat, &seatListener, &self);
        }
    },
    [](void* data, wl_registry*, uint32_t global) {
        auto& self = *static_cast<Impl*>(data);
        std::erase_if(self.outputs, [&self, global](const auto& output) {
            if (output->global != global) return false;
            if (self.entered == output.get()) self.entered = nullptr;
            return true;
        });
        self.redraw();
    },
};

const wl_output_listener LayerWindow::Impl::outputListener{
    [](void* data, wl_output*, int32_t, int32_t, int32_t, int32_t, int32_t,
       const char*, const char*, int32_t transform) {
        static_cast<Output*>(data)->transform = transform;
    },
    [](void* data, wl_output*, uint32_t flags, int32_t w, int32_t h, int32_t) {
        if (flags & WL_OUTPUT_MODE_CURRENT) static_cast<Output*>(data)->mode = QSize(w, h);
    },
    [](void* data, wl_output*) {
        auto& output = *static_cast<Output*>(data);
        if (output.owner.entered == &output) {
            output.owner.resizeForOutput();
            output.owner.redraw();
        }
    },
    [](void* data, wl_output*, int32_t factor) {
        auto& output = *static_cast<Output*>(data);
        output.scale = std::max(1, factor);
        if (output.owner.entered == &output) output.owner.redraw();
    },
    [](void* data, wl_output*, const char* name) { static_cast<Output*>(data)->name = QString::fromUtf8(name); },
    [](void*, wl_output*, const char*) {},
};

const wl_surface_listener LayerWindow::Impl::surfaceListener{
    [](void* data, wl_surface*, wl_output* output) {
        auto& self = *static_cast<Impl*>(data);
        for (const auto& entry : self.outputs) {
            if (entry->proxy == output) {
                self.entered = entry.get();
                self.resizeForOutput();
                self.redraw();
                break;
            }
        }
    },
    [](void* data, wl_surface*, wl_output* output) {
        auto& self = *static_cast<Impl*>(data);
        if (self.entered && self.entered->proxy == output) {
            self.entered = nullptr;
            self.redraw();
        }
    },
    [](void* data, wl_surface*, int32_t scale) {
        auto& self = *static_cast<Impl*>(data);
        self.preferredScale = std::max(1, scale);
        self.redraw();
    },
    [](void*, wl_surface*, uint32_t) {},
};

const zwlr_layer_surface_v1_listener LayerWindow::Impl::layerListener{
    [](void* data, zwlr_layer_surface_v1* layer, uint32_t serial, uint32_t width, uint32_t height) {
        auto& self = *static_cast<Impl*>(data);
        zwlr_layer_surface_v1_ack_configure(layer, serial);
        if (width > 16384 || height > 16384) {
            self.fail("Invalid layer-shell configure size");
            return;
        }
        self.logical = QSize(width ? static_cast<int>(width) : self.requested.width(),
                             height ? static_cast<int>(height) : self.requested.height());
        self.redraw();
    },
    [](void* data, zwlr_layer_surface_v1*) {
        auto& self = *static_cast<Impl*>(data);
        self.closed = true;
        self.fade.stop();
        self.repeat.stop();
        if (self.callbacks.dismissed) self.callbacks.dismissed();
        else QCoreApplication::quit();
    },
};

const wl_buffer_listener LayerWindow::Impl::bufferListener{
    [](void* data, wl_buffer*) {
        auto& buffer = *static_cast<Buffer*>(data);
        buffer.busy = false;
        if (buffer.owner.needsFrame) buffer.owner.redraw();
    },
};

const wl_seat_listener LayerWindow::Impl::seatListener{
    [](void* data, wl_seat* seat, uint32_t capabilities) {
        auto& self = *static_cast<Impl*>(data);
        if ((capabilities & WL_SEAT_CAPABILITY_POINTER) && !self.pointer) {
            self.pointer = wl_seat_get_pointer(seat);
            wl_pointer_add_listener(self.pointer, &pointerListener, &self);
        } else if (!(capabilities & WL_SEAT_CAPABILITY_POINTER) && self.pointer) {
            wl_pointer_release(self.pointer);
            self.pointer = nullptr;
            self.pressed.reset();
            self.movePointer({-1, -1});
        }
        if (!self.callbacks.key) return;
        if ((capabilities & WL_SEAT_CAPABILITY_KEYBOARD) && !self.keyboard) {
            self.keyboard = wl_seat_get_keyboard(seat);
            wl_keyboard_add_listener(self.keyboard, &keyboardListener, &self);
        } else if (!(capabilities & WL_SEAT_CAPABILITY_KEYBOARD) && self.keyboard) {
            wl_keyboard_release(self.keyboard);
            self.keyboard = nullptr;
            self.repeat.stop();
            self.repeatingKey.reset();
        }
    },
    [](void*, wl_seat*, const char*) {},
};

const wl_pointer_listener LayerWindow::Impl::pointerListener{
    [](void* data, wl_pointer*, uint32_t, wl_surface*, wl_fixed_t x, wl_fixed_t y) {
        auto& self = *static_cast<Impl*>(data);
        self.movePointer({wl_fixed_to_double(x), wl_fixed_to_double(y)});
    },
    [](void* data, wl_pointer*, uint32_t, wl_surface*) {
        auto& self = *static_cast<Impl*>(data);
        self.pressed.reset();
        self.movePointer({-1, -1});
    },
    [](void* data, wl_pointer*, uint32_t, wl_fixed_t x, wl_fixed_t y) {
        auto& self = *static_cast<Impl*>(data);
        self.movePointer({wl_fixed_to_double(x), wl_fixed_to_double(y)});
        if (self.pressed && self.pressedButton == BTN_LEFT && self.callbacks.drag)
            self.callbacks.drag(self.position, false);
    },
    [](void* data, wl_pointer*, uint32_t, uint32_t, uint32_t button, uint32_t state) {
        auto& self = *static_cast<Impl*>(data);
        if (self.leaving) return;
        if (button != BTN_LEFT && button != BTN_RIGHT && button != BTN_MIDDLE) return;
        const auto& click = button == BTN_LEFT ? self.callbacks.click :
            button == BTN_RIGHT ? self.callbacks.secondaryClick : self.callbacks.middleClick;
        if (state == WL_POINTER_BUTTON_STATE_PRESSED) {
            if (click || (button == BTN_LEFT && self.callbacks.drag)) {
                self.pressed = self.position;
                self.pressedButton = button;
                if (button == BTN_LEFT && self.callbacks.drag) self.callbacks.drag(self.position, false);
            }
        } else if (button == self.pressedButton) {
            if (self.pressed) {
                if (button == BTN_LEFT && self.callbacks.drag) self.callbacks.drag(self.position, true);
                if (QLineF(*self.pressed, self.position).length() < 8 && click) click(self.position);
            }
            self.pressed.reset();
        }
        self.redraw();
    },
    [](void* data, wl_pointer*, uint32_t, uint32_t axis, wl_fixed_t value) {
        auto& self = *static_cast<Impl*>(data);
        if (!self.leaving && axis == WL_POINTER_AXIS_VERTICAL_SCROLL && self.callbacks.scroll)
            self.callbacks.scroll(wl_fixed_to_double(value));
    },
    [](void*, wl_pointer*) {},
    [](void*, wl_pointer*, uint32_t) {},
    [](void*, wl_pointer*, uint32_t, uint32_t) {},
    [](void*, wl_pointer*, uint32_t, int32_t) {},
    nullptr,
#ifdef WL_POINTER_AXIS_RELATIVE_DIRECTION_SINCE_VERSION
    nullptr,
#endif
#ifdef WL_POINTER_WARP_SINCE_VERSION
    nullptr,
#endif
};

const wl_keyboard_listener LayerWindow::Impl::keyboardListener{
    [](void* data, wl_keyboard*, uint32_t format, int32_t fd, uint32_t size) {
        auto& self = *static_cast<Impl*>(data);
        if (format != WL_KEYBOARD_KEYMAP_FORMAT_XKB_V1 || size == 0 || size > 16U * 1024U * 1024U) {
            close(fd);
            return;
        }
        auto* map = static_cast<const char*>(mmap(nullptr, size, PROT_READ, MAP_PRIVATE, fd, 0));
        close(fd);
        if (map == MAP_FAILED) return;
        if (!self.xkbContext) self.xkbContext = xkb_context_new(XKB_CONTEXT_NO_FLAGS);
        auto* keymap = self.xkbContext ? xkb_keymap_new_from_buffer(self.xkbContext, map, size,
            XKB_KEYMAP_FORMAT_TEXT_V1, XKB_KEYMAP_COMPILE_NO_FLAGS) : nullptr;
        munmap(const_cast<char*>(map), size);
        if (!keymap) return;
        if (self.xkbState) xkb_state_unref(self.xkbState);
        self.xkbState = xkb_state_new(keymap);
        xkb_keymap_unref(keymap);
    },
    [](void*, wl_keyboard*, uint32_t, wl_surface*, wl_array*) {},
    [](void* data, wl_keyboard*, uint32_t, wl_surface*) {
        auto& self = *static_cast<Impl*>(data);
        self.repeat.stop();
        self.repeatingKey.reset();
    },
    [](void* data, wl_keyboard*, uint32_t, uint32_t, uint32_t key, uint32_t state) {
        auto& self = *static_cast<Impl*>(data);
        if (state == WL_KEYBOARD_KEY_STATE_PRESSED) {
            self.sendKey(key);
            if (!self.leaving && self.xkbState && self.repeatRate > 0 &&
                xkb_keymap_key_repeats(xkb_state_get_keymap(self.xkbState), key + 8)) {
                self.repeatingKey = key;
                self.repeat.start(self.repeatDelay);
            }
        } else if (self.repeatingKey == key) {
            self.repeat.stop();
            self.repeatingKey.reset();
        }
    },
    [](void* data, wl_keyboard*, uint32_t, uint32_t depressed, uint32_t latched, uint32_t locked, uint32_t group) {
        auto& self = *static_cast<Impl*>(data);
        if (self.xkbState) xkb_state_update_mask(self.xkbState, depressed, latched, locked, 0, 0, group);
    },
    [](void* data, wl_keyboard*, int32_t rate, int32_t delay) {
        auto& self = *static_cast<Impl*>(data);
        self.repeatRate = rate;
        self.repeatDelay = std::max(1, delay);
        if (rate <= 0) self.repeat.stop();
    },
};

LayerWindow::LayerWindow(Options options, Callbacks callbacks)
    : impl_(std::make_unique<Impl>(std::move(options), std::move(callbacks))) {}
LayerWindow::~LayerWindow() = default;
bool LayerWindow::start() { return impl_->start(); }
void LayerWindow::redraw() { impl_->redraw(); }
void LayerWindow::fadeOut(std::function<void()> finished) { impl_->fadeOut(std::move(finished)); }
void LayerWindow::resize(QSize size, int zone) { impl_->resize(size, zone); }
QSize LayerWindow::outputSize() const { return impl_->outputSize(impl_->entered); }
void LayerWindow::showTooltip(QPoint position, QSize size, const std::function<void(QPainter&)>& paint) {
    impl_->showTooltip(position, size, paint);
}
void LayerWindow::hideTooltip() {
    if (!impl_->tooltip) return;
    impl_->clearTooltip();
    impl_->flush();
}
QString LayerWindow::outputName() const { return impl_->entered ? impl_->entered->name : impl_->options.output; }
QPointF LayerWindow::pointerPosition() const { return impl_->position; }

}  // namespace silenwm
