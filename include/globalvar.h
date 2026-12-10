/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef __GLOBALVAR_H
#define __GLOBALVAR_H

#include <param.h>
#include <driver.h>
#include <linux/err.h>
#include <linux/uuid.h>
#include <stringlist.h>

extern struct device global_device;

struct globalvar_scope;

/**
 * globalvar_scope_push - snapshot a set of globalvars
 * @...: fnmatch() patterns of the globalvar names to snapshot
 *
 * See __globalvar_scope_push(). The scope borrows the patterns until
 * globalvar_scope_pop(). Collecting them in a static array makes the
 * compiler reject patterns that don't live that long, as only string
 * literals and addresses of static objects are allowed as initializers.
 *
 * Return: the scope to be passed to globalvar_scope_pop()
 */
#define globalvar_scope_push(...) ({					\
	static const char * const __patterns[] = { __VA_ARGS__, NULL };	\
	__globalvar_scope_push(__patterns);				\
})

#ifdef CONFIG_GLOBALVAR

static inline const char *globalvar_get(const char *name)
{
	return dev_get_param(&global_device, name);
}

int globalvar_add_simple(const char *name, const char *value);

void globalvar_remove(const char *name);
char *globalvar_get_match(const char *match, const char *separator);
void globalvar_set_match(const char *match, const char *val);
void globalvar_set(const char *name, const char *val);

struct globalvar_scope *__globalvar_scope_push(const char * const *patterns);
void globalvar_scope_pop(struct globalvar_scope *scope);

int globalvar_add_simple_string(const char *name, char **value);
int globalvar_add_simple_int(const char *name, int *value,
			     const char *format);
int globalvar_add_simple_uint64(const char *name, u64 *value,
				const char *format);
int globalvar_add_bool(const char *name,
		       int (*set)(struct param_d *, void *),
		       int *value, void *priv);
int globalvar_add_simple_enum(const char *name,	int *value,
			      const char * const *names, int max);
int globalvar_add_simple_bitmask(const char *name, unsigned long *value,
				 const char * const *names, int max);
int globalvar_add_simple_ip(const char *name, IPaddr_t *ip);
int globalvar_add_simple_uuid(const char *name, uuid_t *uuid);
int globalvar_add_simple_guid(const char *name, guid_t *guid);

int nvvar_load(void);
void nvvar_print(void);
int nvvar_add(const char *name, const char *value);
int nvvar_remove(const char *name);
void globalvar_print(void);

void dev_param_init_from_nv(struct device *dev, const char *name);
void globalvar_alias_deprecated(const char *oldname, const char *newname);

#else
static inline const char *globalvar_get(const char *name)
{
	return NULL;
}

static inline int globalvar_add_simple(const char *name, const char *value)
{
	return 0;
}

static inline int globalvar_add_simple_string(const char *name, char **value)
{
	return 0;
}

static inline int globalvar_add_simple_int(const char *name,
		int *value, const char *format)
{
	return 0;
}

static inline int globalvar_add_simple_uint64(const char *name,
		u64 *value, const char *format)
{
	return 0;
}

static inline int globalvar_add_bool(const char *name,
		int (*set)(struct param_d *, void *),
		int *value, void *priv)
{
	return 0;
}

static inline int globalvar_add_simple_enum(const char *name,
		int *value, const char * const *names, int max)
{
	return 0;
}

static inline int globalvar_add_simple_bitmask(const char *name,
					       unsigned long *value,
					       const char * const *names,
					       int max)
{
	return 0;
}

static inline int globalvar_add_simple_ip(const char *name,
		IPaddr_t *ip)
{
	return 0;
}

static inline int globalvar_add_simple_uuid(const char *name, uuid_t *uuid)
{
	return 0;
}
static inline int globalvar_add_simple_guid(const char *name, guid_t *guid)
{
	return 0;
}

static inline void globalvar_remove(const char *name) {}

static inline void globalvar_print(void) {}

static inline char *globalvar_get_match(const char *match, const char *separator)
{
	return NULL;
}

static inline void globalvar_set_match(const char *match, const char *val) {}

static inline void globalvar_set(const char *name, const char *val) {}

static inline struct globalvar_scope *
__globalvar_scope_push(const char * const *patterns)
{
	return NULL;
}

static inline void globalvar_scope_pop(struct globalvar_scope *scope) {}

static inline int nvvar_load(void)
{
	return 0;
}

static inline void nvvar_print(void) {}

static inline int nvvar_add(const char *name, const char *value)
{
	return 0;
}

static inline int nvvar_remove(const char *name)
{
	return 0;
}

static inline int nvvar_save(void)
{
	return 0;
}

static inline void dev_param_init_from_nv(struct device *dev,
					  const char *name)
{
}

static inline void globalvar_alias_deprecated(const char *newname, const char *oldname)
{
}

#endif

void nv_var_set_clean(void);
void nv_var_set_persistable(void);
int nvvar_save(void);
int nv_complete(struct string_list *sl, char *instr);
int global_complete(struct string_list *sl, char *instr);

static inline int globalvar_add_simple_bool(const char *name, int *value)
{
	return globalvar_add_bool(name, NULL, value, NULL);
}

static inline struct param_d *globalvar_add_param_string(const char *name,
				int (*set)(struct param_d *p, void *priv),
				int (*get)(struct param_d *p, void *priv),
				char **value, void *priv)
{
	return IS_ENABLED(CONFIG_GLOBALVAR) ?
		dev_add_param_string(&global_device, name, set, get, value, priv) :
		NULL;
}

static inline struct param_d *globalvar_add_param(const char *name,
				int (*set)(struct bobject *bobj,
					   struct param_d *p, const char *val),
				const char *(*get)(struct bobject *bobj, struct param_d *p))
{
	return IS_ENABLED(CONFIG_GLOBALVAR) ?
		       dev_add_param(&global_device, name, set, get, PARAM_GLOBALVAR_UNQUALIFIED) :
		       NULL;
}

#endif /* __GLOBALVAR_H */
