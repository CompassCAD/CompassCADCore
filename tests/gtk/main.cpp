#include <CCADCore/backends/opengl.hpp>
#include <CCADCore/drawing_io.hpp>
#include <CCADCore/editor.hpp>

#include <epoxy/egl.h>
#include <gtk/gtk.h>

#include <cstddef>
#include <exception>
#include <fstream>
#include <memory>
#include <stdexcept>
#include <string>
#include <utility>

namespace {
using CCADCore::editor::Tool;

struct Demo {
    CCADCore::editor::Editor editor;
    std::unique_ptr<CCADCore::OpenGLBackend> backend;
    GtkGLArea* area = nullptr;
    GtkWidget *window = nullptr, *hud = nullptr, *layers = nullptr, *visible = nullptr,
              *locked = nullptr;
    double x = 0, y = 0, drag_x = 0, drag_y = 0;
    bool syncing = false, panning = false;
    Tool previous = Tool::Select;
};

void* resolve_gl(const char* name) {
    return reinterpret_cast<void*>(eglGetProcAddress(name));
}

void refresh(Demo* demo) {
    const int scale = gtk_widget_get_scale_factor(GTK_WIDGET(demo->area));
    const auto position = demo->editor.screen_to_world({demo->x * scale, demo->y * scale});
    char text[256];
    g_snprintf(
        text,
        sizeof(text),
        "X %8.2f    Y %8.2f    |    %zu components    |    zoom %.2f    |    wheel zoom · "
        "middle drag pan · Enter finish polygon",
        position.x,
        position.y,
        demo->editor.shapes().size(),
        demo->editor.camera().zoom);
    gtk_label_set_text(GTK_LABEL(demo->hud), text);
    gtk_gl_area_queue_render(demo->area);
}

void realize(GtkGLArea* area, Demo* demo) {
    gtk_gl_area_make_current(area);
    if (gtk_gl_area_get_error(area))
        return;

    try {
        demo->backend = std::make_unique<CCADCore::OpenGLBackend>(resolve_gl);
    } catch (const std::exception& error) {
        GError* gl_error = g_error_new_literal(G_IO_ERROR, G_IO_ERROR_FAILED, error.what());
        gtk_gl_area_set_error(area, gl_error);
        g_error_free(gl_error);
    }
}

void unrealize(GtkGLArea* area, Demo* demo) {
    gtk_gl_area_make_current(area);
    demo->backend.reset();
}

gboolean render(GtkGLArea* area, GdkGLContext*, Demo* demo) {
    if (!demo->backend)
        return FALSE;

    auto* widget = GTK_WIDGET(area);
    const int scale = gtk_widget_get_scale_factor(widget);
    demo->editor.render(
        *demo->backend,
        gtk_widget_get_width(widget) * scale,
        gtk_widget_get_height(widget) * scale);
    return TRUE;
}

void drag_begin(GtkGestureDrag* gesture, double x, double y, Demo* demo) {
    gtk_widget_grab_focus(GTK_WIDGET(demo->area));
    demo->x = demo->drag_x = x;
    demo->y = demo->drag_y = y;

    if (gtk_gesture_single_get_current_button(GTK_GESTURE_SINGLE(gesture)) == GDK_BUTTON_MIDDLE) {
        demo->previous = demo->editor.tool();
        demo->editor.set_tool(Tool::Pan);
        demo->panning = true;
    }

    const int scale = gtk_widget_get_scale_factor(GTK_WIDGET(demo->area));
    demo->editor.pointer_down(x * scale, y * scale);
    refresh(demo);
}

void drag_update(GtkGestureDrag*, double x, double y, Demo* demo) {
    demo->x = demo->drag_x + x;
    demo->y = demo->drag_y + y;

    const int scale = gtk_widget_get_scale_factor(GTK_WIDGET(demo->area));
    demo->editor.pointer_move(demo->x * scale, demo->y * scale);
    refresh(demo);
}

void drag_end(GtkGestureDrag*, double x, double y, Demo* demo) {
    demo->x = demo->drag_x + x;
    demo->y = demo->drag_y + y;

    const int scale = gtk_widget_get_scale_factor(GTK_WIDGET(demo->area));
    demo->editor.pointer_up(demo->x * scale, demo->y * scale);
    if (demo->panning) {
        demo->editor.set_tool(demo->previous);
        demo->panning = false;
    }
    refresh(demo);
}

void motion(GtkEventControllerMotion*, double x, double y, Demo* demo) {
    demo->x = x;
    demo->y = y;

    const int scale = gtk_widget_get_scale_factor(GTK_WIDGET(demo->area));
    demo->editor.pointer_move(x * scale, y * scale);
    refresh(demo);
}

gboolean scroll(GtkEventControllerScroll*, double, double dy, Demo* demo) {
    const int scale = gtk_widget_get_scale_factor(GTK_WIDGET(demo->area));
    demo->editor.wheel(demo->x * scale, demo->y * scale, -dy * 120);
    refresh(demo);
    return TRUE;
}

gboolean key(GtkEventControllerKey*, guint keyval, guint, GdkModifierType state, Demo* demo) {
    using Key = CCADCore::editor::Key;

    if (keyval == GDK_KEY_Delete || keyval == GDK_KEY_BackSpace) {
        demo->editor.key_down(Key::Delete);
    } else if (keyval == GDK_KEY_Escape) {
        demo->editor.key_down(Key::Escape);
    } else if (keyval == GDK_KEY_Return || keyval == GDK_KEY_KP_Enter) {
        demo->editor.key_down(Key::Enter);
    } else if ((state & GDK_CONTROL_MASK) && (keyval == GDK_KEY_z || keyval == GDK_KEY_Z)) {
        if (state & GDK_SHIFT_MASK)
            demo->editor.redo();
        else
            demo->editor.undo();
    } else if ((state & GDK_CONTROL_MASK) && keyval == GDK_KEY_y) {
        demo->editor.redo();
    } else {
        return FALSE;
    }

    refresh(demo);
    return TRUE;
}

void sync_layer(Demo* demo) {
    const int index = gtk_combo_box_get_active(GTK_COMBO_BOX(demo->layers));
    if (index < 0 || static_cast<std::size_t>(index) >= demo->editor.layers().size())
        return;

    const auto layer = demo->editor.layers()[index];
    demo->syncing = true;
    gtk_check_button_set_active(GTK_CHECK_BUTTON(demo->visible), layer.visible);
    gtk_check_button_set_active(GTK_CHECK_BUTTON(demo->locked), layer.locked);
    demo->syncing = false;
    demo->editor.set_active_layer(index);
    refresh(demo);
}

void file_dialog(Demo* demo, bool save) {
    auto* chooser = gtk_file_chooser_native_new(
        save ? "Save drawing" : "Open drawing",
        GTK_WINDOW(demo->window),
        save ? GTK_FILE_CHOOSER_ACTION_SAVE : GTK_FILE_CHOOSER_ACTION_OPEN,
        save ? "Save" : "Open",
        "Cancel");
    if (save)
        gtk_file_chooser_set_current_name(GTK_FILE_CHOOSER(chooser), "drawing.ccad");

    auto* filter = gtk_file_filter_new();
    gtk_file_filter_set_name(filter, "Compass drawings (*.ccad)");
    gtk_file_filter_add_pattern(filter, "*.ccad");
    gtk_file_chooser_add_filter(GTK_FILE_CHOOSER(chooser), filter);
    g_object_set_data(G_OBJECT(chooser), "save", GINT_TO_POINTER(save));

    g_signal_connect(
        chooser,
        "response",
        G_CALLBACK(+[](GtkNativeDialog* dialog, int response, Demo* demo) {
            if (response == GTK_RESPONSE_ACCEPT) {
                GFile* file = gtk_file_chooser_get_file(GTK_FILE_CHOOSER(dialog));
                char* path = file ? g_file_get_path(file) : nullptr;

                try {
                    if (!path)
                        throw std::runtime_error("A local file is required");

                    std::string filename(path);
                    if (GPOINTER_TO_INT(g_object_get_data(G_OBJECT(dialog), "save"))) {
                        if (filename.size() < 5 || filename.substr(filename.size() - 5) != ".ccad")
                            filename += ".ccad";

                        std::ofstream out(filename, std::ios::binary);
                        if (!out)
                            throw std::runtime_error("Cannot open file");
                        CCADCore::editor::save_drawing(demo->editor, out);
                        if (!out)
                            throw std::runtime_error("Cannot write file");
                    } else {
                        std::ifstream in(filename, std::ios::binary);
                        if (!in)
                            throw std::runtime_error("Cannot open file");
                        CCADCore::editor::load_drawing(demo->editor, in);
                    }
                    refresh(demo);
                } catch (const std::exception& error) {
                    GtkWidget* message = gtk_message_dialog_new(
                        GTK_WINDOW(demo->window),
                        GTK_DIALOG_MODAL,
                        GTK_MESSAGE_ERROR,
                        GTK_BUTTONS_CLOSE,
                        "%s",
                        error.what());
                    g_signal_connect_swapped(
                        message, "response", G_CALLBACK(gtk_window_destroy), message);
                    gtk_window_present(GTK_WINDOW(message));
                }

                g_free(path);
                if (file)
                    g_object_unref(file);
            }
            g_object_unref(dialog);
        }),
        demo);
    gtk_native_dialog_show(GTK_NATIVE_DIALOG(chooser));
}

void setup_actions(Demo* demo, GtkWidget* actions) {
    auto add_action = [demo, actions](const char* label, void (*callback)(GtkButton*, Demo*)) {
        auto* button = gtk_button_new_with_label(label);
        gtk_box_append(GTK_BOX(actions), button);
        g_signal_connect(button, "clicked", G_CALLBACK(callback), demo);
    };

    add_action("New", +[](GtkButton*, Demo* demo) {
        demo->editor.new_document();
        refresh(demo);
    });
    add_action("Open", +[](GtkButton*, Demo* demo) { file_dialog(demo, false); });
    add_action("Save", +[](GtkButton*, Demo* demo) { file_dialog(demo, true); });
    add_action("Undo", +[](GtkButton*, Demo* demo) {
        demo->editor.undo();
        refresh(demo);
    });
    add_action("Redo", +[](GtkButton*, Demo* demo) {
        demo->editor.redo();
        refresh(demo);
    });
    add_action("Delete", +[](GtkButton*, Demo* demo) {
        demo->editor.delete_selected();
        refresh(demo);
    });

    auto* label_entry = gtk_entry_new();
    gtk_entry_set_placeholder_text(GTK_ENTRY(label_entry), "Label text");
    gtk_widget_set_tooltip_text(label_entry, "Text placed by the Label tool");
    gtk_editable_set_text(GTK_EDITABLE(label_entry), "Label");
    gtk_box_append(GTK_BOX(actions), label_entry);
    g_signal_connect(
        label_entry,
        "changed",
        G_CALLBACK(+[](GtkEditable* entry, Demo* demo) {
            demo->editor.set_text(gtk_editable_get_text(entry));
        }),
        demo);
}

GtkWidget* setup_tools(Demo* demo, GtkWidget* root) {
    auto* tools = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 4);
    gtk_box_append(GTK_BOX(root), tools);
    GtkWidget* default_tool = nullptr;

    const std::pair<const char*, Tool> tool_items[] = {
        {"Select", Tool::Select},
        {"Point", Tool::Point},
        {"Line", Tool::Line},
        {"Rectangle", Tool::Rectangle},
        {"Circle", Tool::Circle},
        {"Arc", Tool::Arc},
        {"Polygon", Tool::Polygon},
        {"Measure", Tool::Dimension},
        {"Label", Tool::Text},
        {"Pan", Tool::Pan},
    };
    for (const auto& item : tool_items) {
        auto* button = gtk_toggle_button_new_with_label(item.first);
        gtk_box_append(GTK_BOX(tools), button);
        g_object_set_data(
            G_OBJECT(button), "tool", GINT_TO_POINTER(static_cast<int>(item.second) + 1));
        g_signal_connect(
            button,
            "toggled",
            G_CALLBACK(+[](GtkToggleButton* button, Demo* demo) {
                if (!gtk_toggle_button_get_active(button))
                    return;

                auto* parent = gtk_widget_get_parent(GTK_WIDGET(button));
                for (auto* widget = gtk_widget_get_first_child(parent); widget;
                     widget = gtk_widget_get_next_sibling(widget)) {
                    if (widget != GTK_WIDGET(button) && GTK_IS_TOGGLE_BUTTON(widget))
                        gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(widget), FALSE);
                }

                const int tool =
                    GPOINTER_TO_INT(g_object_get_data(G_OBJECT(button), "tool")) - 1;
                demo->editor.set_tool(static_cast<Tool>(tool));
                refresh(demo);
            }),
            demo);

        if (item.second == Tool::Select)
            default_tool = button;
    }

    auto* snap = gtk_check_button_new_with_label("Snap");
    gtk_box_append(GTK_BOX(tools), snap);
    g_signal_connect(
        snap,
        "toggled",
        G_CALLBACK(+[](GtkCheckButton* button, Demo* demo) {
            demo->editor.set_snap(gtk_check_button_get_active(button));
            refresh(demo);
        }),
        demo);
    return default_tool;
}

void setup_layers(Demo* demo, GtkWidget* root) {
    auto* layerbar = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 6);
    gtk_box_append(GTK_BOX(root), layerbar);
    gtk_box_append(GTK_BOX(layerbar), gtk_label_new("Layer"));

    demo->layers = gtk_combo_box_text_new();
    gtk_combo_box_text_append_text(GTK_COMBO_BOX_TEXT(demo->layers), "Layer 1");
    gtk_box_append(GTK_BOX(layerbar), demo->layers);

    auto* add = gtk_button_new_with_label("+ Layer");
    gtk_box_append(GTK_BOX(layerbar), add);
    demo->visible = gtk_check_button_new_with_label("Visible");
    demo->locked = gtk_check_button_new_with_label("Locked");
    gtk_box_append(GTK_BOX(layerbar), demo->visible);
    gtk_box_append(GTK_BOX(layerbar), demo->locked);
    gtk_combo_box_set_active(GTK_COMBO_BOX(demo->layers), 0);
    gtk_check_button_set_active(GTK_CHECK_BUTTON(demo->visible), TRUE);

    g_signal_connect(
        add,
        "clicked",
        G_CALLBACK(+[](GtkButton*, Demo* demo) {
            const auto index = demo->editor.add_layer();
            const std::string name = "Layer " + std::to_string(index + 1);
            gtk_combo_box_text_append_text(GTK_COMBO_BOX_TEXT(demo->layers), name.c_str());
            gtk_combo_box_set_active(GTK_COMBO_BOX(demo->layers), index);
        }),
        demo);
    g_signal_connect(
        demo->layers,
        "changed",
        G_CALLBACK(+[](GtkComboBox*, Demo* demo) { sync_layer(demo); }),
        demo);

    auto update_layer = +[](GtkCheckButton*, Demo* demo) {
        if (demo->syncing)
            return;

        const int index = gtk_combo_box_get_active(GTK_COMBO_BOX(demo->layers));
        if (index >= 0) {
            demo->editor.set_layer(
                index,
                {bool(gtk_check_button_get_active(GTK_CHECK_BUTTON(demo->visible))),
                 bool(gtk_check_button_get_active(GTK_CHECK_BUTTON(demo->locked)))});
        }
        refresh(demo);
    };
    g_signal_connect(demo->visible, "toggled", G_CALLBACK(update_layer), demo);
    g_signal_connect(demo->locked, "toggled", G_CALLBACK(update_layer), demo);
}

void setup_canvas(Demo* demo, GtkWidget* root) {
    demo->area = GTK_GL_AREA(gtk_gl_area_new());
    gtk_gl_area_set_required_version(demo->area, 3, 3);
    gtk_gl_area_set_allowed_apis(demo->area, GDK_GL_API_GL);
    gtk_widget_set_vexpand(GTK_WIDGET(demo->area), TRUE);
    gtk_widget_set_focusable(GTK_WIDGET(demo->area), TRUE);
    gtk_box_append(GTK_BOX(root), GTK_WIDGET(demo->area));

    demo->hud = gtk_label_new("");
    gtk_widget_add_css_class(demo->hud, "hud");
    gtk_label_set_xalign(GTK_LABEL(demo->hud), 0);
    gtk_box_append(GTK_BOX(root), demo->hud);

    auto* drag = gtk_gesture_drag_new();
    gtk_gesture_single_set_button(GTK_GESTURE_SINGLE(drag), 0);
    gtk_widget_add_controller(GTK_WIDGET(demo->area), GTK_EVENT_CONTROLLER(drag));
    g_signal_connect(drag, "drag-begin", G_CALLBACK(drag_begin), demo);
    g_signal_connect(drag, "drag-update", G_CALLBACK(drag_update), demo);
    g_signal_connect(drag, "drag-end", G_CALLBACK(drag_end), demo);

    auto* movement = gtk_event_controller_motion_new();
    gtk_widget_add_controller(GTK_WIDGET(demo->area), movement);
    g_signal_connect(movement, "motion", G_CALLBACK(motion), demo);

    auto* wheel = gtk_event_controller_scroll_new(GTK_EVENT_CONTROLLER_SCROLL_VERTICAL);
    gtk_widget_add_controller(GTK_WIDGET(demo->area), wheel);
    g_signal_connect(wheel, "scroll", G_CALLBACK(scroll), demo);

    auto* keyboard = gtk_event_controller_key_new();
    gtk_widget_add_controller(GTK_WIDGET(demo->area), keyboard);
    g_signal_connect(keyboard, "key-pressed", G_CALLBACK(key), demo);

    g_signal_connect(demo->area, "realize", G_CALLBACK(realize), demo);
    g_signal_connect(demo->area, "unrealize", G_CALLBACK(unrealize), demo);
    g_signal_connect(demo->area, "render", G_CALLBACK(render), demo);
}

void setup_css() {
    auto* css = gtk_css_provider_new();
    gtk_css_provider_load_from_data(
        css,
        "window, box {background:#11181b;color:#d1e1dc;} "
        "button,combobox {background:#202b2e;color:#d1e1dc;border:1px solid #344541;"
        "border-radius:4px;} "
        "button:checked {background:#245849;} "
        ".hud {color:#70e5a1;font-family:monospace;}",
        -1);
    gtk_style_context_add_provider_for_display(
        gdk_display_get_default(),
        GTK_STYLE_PROVIDER(css),
        GTK_STYLE_PROVIDER_PRIORITY_APPLICATION);
    g_object_unref(css);
}

void activate(GtkApplication* app, gpointer) {
    GtkWidget* window = gtk_application_window_new(app);
    auto* demo = new Demo;
    demo->window = window;
    g_object_set_data_full(
        G_OBJECT(window), "demo", demo, [](gpointer data) { delete static_cast<Demo*>(data); });
    gtk_window_set_title(GTK_WINDOW(window), "CompassCAD Core (GTK)");
    gtk_window_set_default_size(GTK_WINDOW(window), 1100, 720);

    setup_css();

    auto* root = gtk_box_new(GTK_ORIENTATION_VERTICAL, 6);
    gtk_widget_set_margin_top(root, 8);
    gtk_widget_set_margin_bottom(root, 8);
    gtk_widget_set_margin_start(root, 8);
    gtk_widget_set_margin_end(root, 8);
    gtk_window_set_child(GTK_WINDOW(window), root);

    auto* actions = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 4);
    gtk_box_append(GTK_BOX(root), actions);
    setup_actions(demo, actions);
    GtkWidget* default_tool = setup_tools(demo, root);
    setup_layers(demo, root);
    setup_canvas(demo, root);

    gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(default_tool), TRUE);
    refresh(demo);
    gtk_window_present(GTK_WINDOW(window));
}
} // namespace

int main(int argc, char** argv) {
    auto* app = gtk_application_new(
        "dev.CCADCorecad.CoreDemo", static_cast<GApplicationFlags>(0));
    g_signal_connect(app, "activate", G_CALLBACK(activate), nullptr);
    const int status = g_application_run(G_APPLICATION(app), argc, argv);
    g_object_unref(app);
    return status;
}
