/* SPDX-License-Identifier: GPL-2.0-or-later */
/* The real file port and private stores on the modeled volume, attached
 * to the APPLY fixture for one file object. Every other object keeps the
 * fake ports. */
#include "tportfile.c"

static struct real_system model_system;
static struct setup_object model_object;
static struct setup_files_port fake_files;
static struct setup_apply_port fake_apply;
static unsigned route_first, route_last;

static int routed(const struct setup_object *o)
{
    return o->kind == OBJ_FILE && !lstrcmpA(o->name, model_object.name) &&
           !lstrcmpA(o->value, model_object.value);
}

static enum setup_status model_inspect(void *ctx, const struct setup_object *o,
                                       struct setup_snapshot *s)
{
    return routed(o) ? inspect(&model_system, o, s) : fake_files.inspect(ctx, o, s);
}

static enum setup_status model_replace(void *ctx, const struct setup_object *o,
                                       const struct setup_snapshot *s,
                                       const struct setup_snapshot *before)
{
    if (routed(o)) {
        enum setup_status status;
        if (!route_first)
            route_first = operations + 1;
        status = replace_checked(&model_system, o, s, before);
        route_last = operations;
        return status;
    }
    return fake_files.replace_checked ? fake_files.replace_checked(ctx, o, s, before) :
           fake_files.replace(ctx, o, s);
}

static enum setup_status model_flush_file(void *ctx, const struct setup_object *o)
{
    return routed(o) ? flush_file(&model_system, o) : fake_files.flush_file(ctx, o);
}

static enum setup_status model_flush_namespace(void *ctx, const struct setup_object *o)
{
    return routed(o) ? flush_namespace(&model_system, o) : fake_files.flush_namespace(ctx, o);
}

static enum setup_status model_image(void *ctx, const struct setup_object *o,
                                     const struct setup_snapshot *s)
{
    return routed(o) ? image(&model_system, o, s) : fake_apply.image(ctx, o, s);
}

static enum setup_status model_save(void *ctx, const struct setup_step *s)
{
    if (s->action == STEP_PROVIDER_REGISTRATION || !routed(&s->object))
        return fake_apply.save(ctx, s);
    if (!route_first)
        route_first = operations + 1;
    return save(&model_system, s);
}

static enum setup_status model_intermediate(void *ctx, const struct setup_step *s,
                                            const struct setup_snapshot *now)
{
    return routed(&s->object) ? file_intermediate(&model_system, s, now) :
           fake_apply.file_intermediate(ctx, s, now);
}

static enum setup_status model_read(void *ctx, enum setup_store k, void *p, unsigned n)
{
    (void)ctx;
    return store_read(&model_system, k, p, n);
}

static enum setup_status model_write(void *ctx, enum setup_store k, const void *p, unsigned n)
{
    (void)ctx;
    return store_write(&model_system, k, p, n);
}

static enum setup_status model_flush(void *ctx, enum setup_store k)
{
    (void)ctx;
    return store_flush(&model_system, k);
}

static enum setup_status model_erase(void *ctx, enum setup_store k)
{
    (void)ctx;
    return store_erase(&model_system, k);
}

static enum setup_status model_barrier(void *ctx)
{
    enum setup_status status = barrier(&model_system);
    return status == PORT_OK ? fake_apply.barrier(ctx) : status;
}

static enum setup_status model_retire(void *ctx, const struct setup_entry *entries,
                                      unsigned count)
{
    (void)ctx;
    return retire(&model_system, entries, count);
}

int model_route_attach(struct setup_ports *ports, struct setup_apply_port *apply,
                       const struct setup_object *o, int ntfs)
{
    model_reset();
    route_first = route_last = 0;
    route_system(&model_system, ntfs);
    use_ntfs = ntfs;
    links = 1;
    record_acls(0);
    model_object = *o;
    fake_files = ports->files;
    fake_apply = *apply;
    ports->files.inspect = model_inspect;
    ports->files.replace_checked = model_replace;
    ports->files.flush_file = model_flush_file;
    ports->files.flush_namespace = model_flush_namespace;
    apply->image = model_image;
    apply->save = model_save;
    apply->file_intermediate = model_intermediate;
    apply->read = model_read;
    apply->write = model_write;
    apply->flush = model_flush;
    apply->erase = model_erase;
    apply->barrier = model_barrier;
    apply->retire = model_retire;
    return route_qualified(&model_system);
}

/* An installed image with the new-file descriptor on NTFS. */
int model_route_install(const struct setup_object *o, unsigned char byte,
                        struct setup_snapshot *token)
{
    struct private_security security;
    struct model_file *f;
    char path[SETUP_ROOT];
    if (!target_path(&model_system, o, path) || !(f = model_find(path, 1)) ||
        !model_store((unsigned)(f - media), 0, &byte, 1))
        return 0;
    f->attrs = FILE_ATTRIBUTE_ARCHIVE;
    if (use_ntfs) {
        private_attributes(&security, &model_system, 1, 1);
        security.descriptor.Group = (PSID)&admin_sid;
        f->security_size = sizeof(f->security);
        if (!MakeSelfRelativeSD(&security.descriptor, f->security, &f->security_size))
            return 0;
        f->security_size = GetSecurityDescriptorLength(f->security);
    }
    return model_durable() && inspect(&model_system, o, token) == PORT_OK &&
           token->presence == STATE_PRESENT;
}

int model_route_source(const struct setup_object *o, unsigned char byte,
                       struct setup_snapshot *token)
{
    return model_source(&model_system, o, byte, token);
}

void model_route_cut(unsigned n)
{
    operations = 0;
    cut = n;
    interrupted = 0;
}

/* Start the window again: at the next image save, or without one at the
 * next write of the routed file. */
void model_route_mark(void)
{
    route_first = route_last = 0;
}

/* The modeled effects from the first image save of the routed step
 * through its last write, in an uninterrupted run. */
void model_route_window(unsigned *first, unsigned *last)
{
    *first = route_first;
    *last = route_last;
}

int model_route_power(int lost)
{
    cut = interrupted = 0;
    return model_power(lost);
}

int model_route_state(const struct setup_object *o, struct setup_snapshot *s)
{
    return inspect(&model_system, o, s) == PORT_OK;
}

unsigned model_route_litter(void)
{
    return litter();
}
