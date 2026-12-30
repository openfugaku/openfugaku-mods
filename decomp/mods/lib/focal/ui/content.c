#include "focal_content.h"
#include "ui_internal.h"

struct content {
    Focal_LayerComponent component;
    const void *context;
    const void *environment;
};

static int place(void *state, uint16_t layer, double now_ms)
{
    const struct content *content = state;
    struct Focal_UI *ui = Focal_current();
    const struct Focal_Layer *host = &ui->tree->layers[layer];
    const void *environment = ui->layout.environment;
    (void)now_ms;
    ui->layout.environment = content->environment;
    if (Focal_LayerLayout_host(&ui->layout, layer, Focal_childID(host->model.id, 1),
            ui->layout.passes, host->model.width, host->model.height, content->component,
            content->context) == FOCAL_LAYER_NONE) {
        ui->error = 1;
        ui->error_name = "Focal_Content.layout";
    }
    ui->layout.environment = environment;
    return 0;
}

void Focal_Content(Clay_ElementId id, Focal_LayerComponent component,
                   const void *context, Clay_ElementDeclaration definition)
{
    FOCAL_COMPONENT(Content) {
        FOCAL_KEYED(id.id) {
            struct content *state = FOCAL_STATE(struct content);
            if (!state) return;
            state->component = component;
            state->context = context;
            state->environment = Focal_current()->layout.environment;
            Focal_own(id.id, 0, 0, place, state);
            definition.layer = true;
            Focal_LayerLayout_openInline(id);
            Clay__ConfigureOpenElement(CLAY__CONFIG_WRAPPER(Clay_ElementDeclaration, definition));
            Clay__CloseElement();
            Focal_LayerLayout_closeInline();
        }
    }
}

void Focal_Content_refresh(uint32_t id)
{
    const uint16_t layer = Focal_Layer_index(id);
    if (layer != FOCAL_LAYER_NONE) Focal_setNeedsPlace(layer);
}
