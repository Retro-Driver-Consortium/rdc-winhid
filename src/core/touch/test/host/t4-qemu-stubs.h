/* SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef T4_QEMU_STUBS_H
#define T4_QEMU_STUBS_H

/* The model runs its own I2C callbacks against these QEMU declarations. */
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define ARRAY_SIZE(a) (sizeof(a) / sizeof((a)[0]))
#define MAX(a, b) ((a) > (b) ? (a) : (b))
#define MIN(a, b) ((a) < (b) ? (a) : (b))

typedef struct { bool realized; } DeviceState;
typedef DeviceState Object;
typedef struct { DeviceState dev; } I2CSlave;
typedef struct { unsigned unused; } Error, Visitor, QemuConsole;
typedef struct { unsigned unused; } QemuInputHandlerState, MemoryRegion;
typedef struct { unsigned unused; } ObjectClass;
typedef struct {
    const char *name;
    size_t offset;
    uint32_t default_value;
} Property;
typedef int *qemu_irq;
typedef unsigned long hwaddr;

#define OBJECT_DECLARE_SIMPLE_TYPE(type, name) \
    typedef struct type type; \
    static type *name(void *object) { return (type *)object; }
#define DEVICE(obj) ((DeviceState *)(obj))
#define OBJECT(obj) ((Object *)(obj))
#define DEVICE_CLASS(obj) ((DeviceClass *)(obj))
#define I2C_SLAVE_CLASS(obj) ((I2CSlaveClass *)(obj))

enum i2c_event { I2C_START_SEND, I2C_START_RECV, I2C_FINISH };
enum { INPUT_EVENT_KIND_BTN, INPUT_EVENT_KIND_REL, INPUT_EVENT_KIND_ABS, INPUT_EVENT_KIND_KEY };
enum { INPUT_EVENT_MASK_BTN = 1, INPUT_EVENT_MASK_REL = 2,
       INPUT_EVENT_MASK_ABS = 4, INPUT_EVENT_MASK_KEY = 8 };
enum { INPUT_AXIS_X, INPUT_AXIS_Y };
enum { INPUT_BUTTON_LEFT, INPUT_BUTTON_RIGHT, INPUT_BUTTON_MIDDLE,
       INPUT_BUTTON_WHEEL_UP, INPUT_BUTTON_WHEEL_DOWN };
enum { DEVICE_LITTLE_ENDIAN, DEVICE_CATEGORY_INPUT };
enum {
    Q_KEY_CODE_A, Q_KEY_CODE_B, Q_KEY_CODE_C, Q_KEY_CODE_D, Q_KEY_CODE_E,
    Q_KEY_CODE_F, Q_KEY_CODE_G, Q_KEY_CODE_H, Q_KEY_CODE_I, Q_KEY_CODE_J,
    Q_KEY_CODE_K, Q_KEY_CODE_L, Q_KEY_CODE_M, Q_KEY_CODE_N, Q_KEY_CODE_O,
    Q_KEY_CODE_P, Q_KEY_CODE_Q, Q_KEY_CODE_R, Q_KEY_CODE_S, Q_KEY_CODE_T,
    Q_KEY_CODE_U, Q_KEY_CODE_V, Q_KEY_CODE_W, Q_KEY_CODE_X, Q_KEY_CODE_Y,
    Q_KEY_CODE_Z,
    Q_KEY_CODE_1, Q_KEY_CODE_2, Q_KEY_CODE_3, Q_KEY_CODE_4, Q_KEY_CODE_5, Q_KEY_CODE_6, Q_KEY_CODE_7, Q_KEY_CODE_8, Q_KEY_CODE_9, Q_KEY_CODE_0,
    Q_KEY_CODE_RET, Q_KEY_CODE_SPC, Q_KEY_CODE_CAPS_LOCK, Q_KEY_CODE_NUM_LOCK,
    Q_KEY_CODE_RIGHT, Q_KEY_CODE_KP_ENTER, Q_KEY_CODE_SHIFT, Q_KEY_CODE_CTRL, Q_KEY_CODE_ALT
};
typedef struct { int axis, value; } InputMoveEvent;
typedef struct { int button; bool down; } InputBtnEvent;
typedef struct { int key; bool down; } QemuInputKeyEvent;
typedef struct {
    int type;
    union {
        InputMoveEvent rel, abs;
        InputBtnEvent btn;
        QemuInputKeyEvent key;
    };
} QemuInputEvent;

typedef struct {
    const char *name;
    unsigned mask;
    void (*event)(DeviceState *, QemuConsole *, QemuInputEvent *);
    void (*sync)(DeviceState *);
} QemuInputHandler;
typedef struct {
    void (*realize)(DeviceState *, Error **);
    const char *desc;
    unsigned categories[1];
} DeviceClass;
typedef struct {
    int (*event)(I2CSlave *, enum i2c_event);
    int (*send)(I2CSlave *, uint8_t);
    uint8_t (*recv)(I2CSlave *);
} I2CSlaveClass;
typedef struct {
    uint64_t (*read)(void *, hwaddr, unsigned);
    void (*write)(void *, hwaddr, uint64_t, unsigned);
    int endianness;
    struct { unsigned min_access_size, max_access_size; } valid;
} MemoryRegionOps;
typedef struct {
    const char *name, *parent;
    unsigned instance_size;
    void (*class_init)(ObjectClass *, const void *);
} TypeInfo;

#define TYPE_I2C_SLAVE "i2c-slave"
#define DEFINE_PROP_STRING(...) { 0 }
#define DEFINE_PROP_UINT32(name, type, field, value) { name, offsetof(type, field), value }
#define DEFINE_PROP_UINT16(...) { 0 }
#define DEFINE_PROP_BOOL(...) { 0 }
#define type_init(fn) typedef int stub_register_type;

static void stw_le_p(uint8_t *p, unsigned value)
{
    p[0] = value & 0xff;
    p[1] = value >> 8;
}

static void qemu_set_irq(qemu_irq irq, int level)
{
    if (irq) *irq = level;
}

static void error_setg(Error **errp, const char *fmt, ...)
{
    static Error error;
    if (errp) *errp = &error;
}

static qemu_irq *stub_irq_out;

static void qdev_init_gpio_out_named(DeviceState *dev, qemu_irq *irq,
                                    const char *name, int count)
{
    (void)dev;
    if (count == 1 && !strcmp(name, "irq")) stub_irq_out = irq;
}
#define qemu_input_key_number_to_qcode(key) (key)
static QemuInputHandlerState *qemu_input_handler_register(DeviceState *dev, const QemuInputHandler *handler)
{
    static QemuInputHandlerState state;
    (void)dev;
    (void)handler;
    return &state;
}
#define qemu_input_handler_activate(...) ((void)0)
#define qemu_input_handler_bind(...) ((void)0)
#define device_class_set_props(...) ((void)0)
#define object_class_property_add_str(...) ((void)0)
#define object_class_property_add(...) ((void)0)
#define visit_type_uint32(...) ((void)0)
#define set_bit(...) ((void)0)
#define type_register_static(...) ((void)0)
#define memory_region_init_io(...) ((void)0)
#define memory_region_add_subregion(...) ((void)0)
#endif
