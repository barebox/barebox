// SPDX-License-Identifier: GPL-2.0-or-later

#include <globalvar.h>
#include <command.h>
#include <common.h>
#include <getopt.h>
#include <malloc.h>
#include <boot.h>
#include <bootm.h>
#include <devboot.h>
#include <fnmatch.h>
#include <complete.h>

#include <linux/stat.h>

static char *next_argv(void *context)
{
	char ***argv = context;
	char *next = **argv;
	(*argv)++;
	return next;
}

static char *next_word(void *context)
{
	return strsep(context, " ");
}

static void boot_set_override(const char **override, const char *val)
{
	free_const(*override);
	/*
	 * Copy the value: if it was taken from a globalvar, the boot entry
	 * may change that globalvar, freeing the original string.
	 */
	*override = val ? xstrdup(val) : NULL;
}

static void boot_free_overrides(struct bootm_overrides *overrides)
{
	free_const(overrides->os_file);
	free_const(overrides->oftree_file);
	free_const(overrides->initrd_file);
}

static int boot_add_override(struct bootm_overrides *overrides, char *var)
{
	const char *val;

	if (!IS_ENABLED(CONFIG_BOOT_OVERRIDE))
		return -ENOSYS;

	var += str_has_prefix(var, "global.");

	val = parse_assignment(var);
	if (!val) {
		val = globalvar_get(var);
		if (isempty(val))
			val = NULL;
	}

	if (!strcmp(var, "bootm.image")) {
		if (isempty(val))
			return -EINVAL;
		boot_set_override(&overrides->os_file, val);
	} else if (!strcmp(var, "bootm.oftree")) {
		boot_set_override(&overrides->oftree_file, val);
	} else if (!strcmp(var, "bootm.initrd")) {
		boot_set_override(&overrides->initrd_file, val);
	} else {
		return -EINVAL;
	}

	return 0;
}

static int bootentries_get_index(struct bootentries *entries, char *id)
{
	struct bootentry *entry;
	int ret, idx = 1;

	if (!id)
		return 0;

	/* To simplify scripting, an empty string is treated as 1 */
	if (*id == '\0')
		return 1;

	ret = kstrtouint(id, 0, &idx);
	if (!ret)
		return idx;
	if (ret != -EINVAL)
		return ret;

	bootentries_for_each_entry(entries, entry) {
		if ((IS_ENABLED(CONFIG_FNMATCH) && !fnmatch(id, entry->path, 0)) ||
		    streq_ptr(id, entry->path))
			return idx;
		idx++;
	}

	return 0;
}

static int do_boot(int argc, char *argv[])
{
	char *freep = NULL;
	int opt, ret = 0, do_list = 0, do_menu = 0;
	int dryrun = 0, verbose = 0, timeout = -1, idx, i = 1;
	char *entry_id = NULL;
	struct bootentries *entries;
	struct bootentry *entry;
	struct bootm_overrides overrides = {};
	struct devboot *devboot = NULL;
	bool do_devboot = devboot_enabled();
	void *handle;
	const char *name;
	char *(*next)(void *);

	while ((opt = getopt(argc, argv, "vldmM:e:t:w:o:D")) > 0) {
		switch (opt) {
		case 'v':
			verbose++;
			break;
		case 'l':
			do_list = 1;
			break;
		case 'd':
			dryrun++;
			break;
		case 'M':
			entry_id = optarg;
			fallthrough;
		case 'm':
			do_menu = 1;
			break;
		case 'e':
			entry_id = optarg;
			break;
		case 't':
			timeout = simple_strtoul(optarg, NULL, 0);
			break;
		case 'w':
			boot_set_watchdog_timeout(simple_strtoul(optarg, NULL, 0));
			break;
		case 'D':
			if (!IS_ENABLED(CONFIG_BOOT_DEVBOOT)) {
				ret = -ENOSYS;
				goto out_overrides;
			}
			do_devboot = true;
			break;
		case 'o':
			ret = boot_add_override(&overrides, optarg);
			if (ret)
				goto out_overrides;
			break;
		default:
			ret = COMMAND_ERROR_USAGE;
			goto out_overrides;
		}
	}

	if (optind < argc) {
		handle = &argv[optind];
		next = next_argv;
	} else {
		const char *def;

		def = getenv("global.boot.default");
		if (!def)
			goto out_overrides;

		handle = freep = xstrdup(def);
		next = next_word;
	}

	if (do_devboot && !do_list) {
		devboot = devboot_start(&overrides);
		if (IS_ERR(devboot)) {
			ret = PTR_ERR(devboot);
			free(freep);
			goto out_overrides;
		}
	}

	entries = bootentries_alloc();

	while ((name = next(&handle)) != NULL) {
		if (!*name)
			continue;
		ret = bootentry_create_from_name(entries, name);
		if (ret <= 0)
			printf("Nothing bootable found on '%s'\n", name);

		if (do_list || do_menu || entry_id)
			continue;

		bootentries_for_each_entry(entries, entry) {
			bootm_merge_overrides(&entry->overrides, &overrides);

			ret = boot_entry(entry, verbose, dryrun);
			if (!ret)
				goto out;
		}

		bootentries_free(entries);
		entries = bootentries_alloc();
	}

	if (list_empty(&entries->entries)) {
		printf("Nothing bootable found\n");
		ret = COMMAND_ERROR;
		goto out;
	}

	if (do_list) {
		bootsources_list(entries);
		ret = 0;
		goto out;
	}

	idx = bootentries_get_index(entries, entry_id);
	if (idx < 0) {
		ret = idx;
		goto out;
	}

	bootentries_for_each_entry(entries, entry)
		bootm_merge_overrides(&entry->overrides, &overrides);

	if (do_menu) {
		bootsources_menu(entries, idx, timeout);

		/* The menu returns only if no entry was booted */
		ret = COMMAND_ERROR;
		goto out;
	}

	bootentries_for_each_entry(entries, entry) {
		if (i++ == idx) {
			ret = boot_entry(entry, verbose, dryrun) ? COMMAND_ERROR : 0;
			goto out;
		}
	}

	printf("No boot entry '%s' found\n", entry_id);
	ret = COMMAND_ERROR;
out:
	bootentries_free(entries);
	free(freep);
	devboot_finish(devboot);
out_overrides:
	boot_free_overrides(&overrides);

	return ret;
}

BAREBOX_CMD_HELP_START(boot)
BAREBOX_CMD_HELP_TEXT("This is for booting based on scripts. Unlike the bootm command which")
BAREBOX_CMD_HELP_TEXT("can boot a single image this command offers the possibility to boot with")
BAREBOX_CMD_HELP_TEXT("scripts (by default placed under /env/boot/).")
BAREBOX_CMD_HELP_TEXT("")
BAREBOX_CMD_HELP_TEXT("BOOTSRC can be:")
BAREBOX_CMD_HELP_TEXT("- a filename under /env/boot/")
BAREBOX_CMD_HELP_TEXT("- a filename under /env/boot/ followed by @ARGUMENT to pass ARGUMENT")
BAREBOX_CMD_HELP_TEXT("   as first argument to the script, e.g. mmc@1 runs /env/boot/mmc 1")
BAREBOX_CMD_HELP_TEXT("   ARGUMENT must start with a slash, dash, underscore, dot or")
BAREBOX_CMD_HELP_TEXT("   alphanumeric character")
BAREBOX_CMD_HELP_TEXT("- a full path to a boot script")
BAREBOX_CMD_HELP_TEXT("- a full path to a bootspec entry")
BAREBOX_CMD_HELP_TEXT("- a device name")
BAREBOX_CMD_HELP_TEXT("- a partition name under /dev/")
BAREBOX_CMD_HELP_TEXT("- a full path to a directory which")
BAREBOX_CMD_HELP_TEXT("   - contains boot scripts, or")
BAREBOX_CMD_HELP_TEXT("   - contains a loader/entries/ directory containing bootspec entries")
#ifdef CONFIG_BOOTCHOOSER
BAREBOX_CMD_HELP_TEXT("- \"bootchooser\": boot with barebox bootchooser")
#endif
#ifdef CONFIG_BOOT_DEFAULTS
BAREBOX_CMD_HELP_TEXT("- \"bootsource\": boot from the device barebox has been started from")
BAREBOX_CMD_HELP_TEXT("- \"diskuuid.*\": boot from disk with specified diskuuid")
BAREBOX_CMD_HELP_TEXT("- \"storage.removable\": boot from removable media")
BAREBOX_CMD_HELP_TEXT("- \"storage.builtin\": boot from non-removable media")
BAREBOX_CMD_HELP_TEXT("- \"storage\": boot from any available media")
#endif
BAREBOX_CMD_HELP_TEXT("DEFAULT and ENTRY can be:")
BAREBOX_CMD_HELP_TEXT("- the numeric index of the menu entry to choose")
BAREBOX_CMD_HELP_TEXT("- the path to the file backing the entry (e.g. bootspec config file)")
#ifdef CONFIG_FNMATCH
BAREBOX_CMD_HELP_TEXT("  with wildcards allowed")
#endif
BAREBOX_CMD_HELP_TEXT("")
BAREBOX_CMD_HELP_TEXT("Multiple bootsources may be given which are probed in order until")
BAREBOX_CMD_HELP_TEXT("one succeeds.")
BAREBOX_CMD_HELP_TEXT("")
BAREBOX_CMD_HELP_TEXT("Options:")
BAREBOX_CMD_HELP_OPT ("-v","Increase verbosity")
BAREBOX_CMD_HELP_OPT ("-d","Dryrun. See what happens but do not actually boot (pass twice to run scripts)")
BAREBOX_CMD_HELP_OPT ("-l","List available boot sources")
BAREBOX_CMD_HELP_OPT ("-m","Show a menu with boot options")
BAREBOX_CMD_HELP_OPT ("-M DEFAULT","Show a menu with boot options with entry DEFAULT preselected")
BAREBOX_CMD_HELP_OPT ("-e ENTRY","Boot only entry ENTRY out of all entries found")
BAREBOX_CMD_HELP_OPT ("-w SECS","Start watchdog with timeout SECS before booting")
#ifdef CONFIG_BOOT_OVERRIDE
BAREBOX_CMD_HELP_OPT ("-o VAR[=VAL]","override VAR (bootm.{image,oftree,initrd}) with VAL")
BAREBOX_CMD_HELP_OPT ("            ","if VAL is not specified, the value of VAR is taken")
#endif
#ifdef CONFIG_BOOT_DEVBOOT
BAREBOX_CMD_HELP_OPT ("-D","devboot: take overrides from a script in global.net.fetchdir")
#endif
BAREBOX_CMD_HELP_OPT ("-t SECS","specify timeout in SECS")
BAREBOX_CMD_HELP_END

BAREBOX_CMD_START(boot)
	.cmd	= do_boot,
	BAREBOX_CMD_DESC("boot from script, device, ...")
	BAREBOX_CMD_OPTS("[-vdlmMewtoD] [BOOTSRC...]")
	BAREBOX_CMD_GROUP(CMD_GRP_BOOT)
	BAREBOX_CMD_HELP(cmd_boot_help)
BAREBOX_CMD_END
