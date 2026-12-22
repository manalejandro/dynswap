/* SPDX-License-Identifier: MIT */
#include "common.h"
#include "config.h"
#include "daemon.h"
#include "log.h"
#include "status.h"
#include "util.h"
#include "version.h"

#include <errno.h>
#include <getopt.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

static void usage(FILE *stream)
{
	fprintf(stream,
		"dynswap %s - pressure-adaptive swap for Linux\n"
		"\n"
		"Usage:\n"
		"  dynswap [OPTIONS] COMMAND\n"
		"\n"
		"Commands:\n"
		"  run          Run the daemon in the foreground (for systemd)\n"
		"  status       Show memory, pressure, swap and policy state\n"
		"  plan         Evaluate the policy once and show the next action\n"
		"  files        List swap files managed by dynswap\n"
		"  check        Check configuration, permissions and kernel features\n"
		"  cleanup      Swap off and delete all managed files\n"
		"  reload       Ask a running daemon to reload its configuration\n"
		"  version      Print the version\n"
		"\n"
		"Options:\n"
		"  -c, --config PATH    Configuration file (default: %s)\n"
		"  -n, --dry-run        Do not create, enable or disable swap\n"
		"  -f, --force          Force cleanup even if swap pages are in use\n"
		"  -j, --json           Emit JSON for status, plan and files\n"
		"  -v, --verbose        Verbose logging and file listings\n"
		"  -q, --quiet          Only log errors\n"
		"      --log-level LVL  error, warn, info, debug or trace\n"
		"  -h, --help           Show this help\n"
		"  -V, --version        Show the version\n"
		"\n"
		"Examples:\n"
		"  sudo dynswap run\n"
		"  dynswap status --verbose\n"
		"  sudo dynswap check\n"
		"  sudo dynswap cleanup --force\n"
		"\n"
		"Project: %s\n",
		DYNSWAP_VERSION, DS_DEFAULT_CONFIG_PATH, DYNSWAP_URL);
}

static int load_configuration(struct ds_config *config, const char *path)
{
	char error[256];

	if (ds_config_load(config, path, false, error, sizeof(error)) != 0) {
		ds_error("%s", error);
		return -1;
	}
	return 0;
}

int main(int argc, char **argv)
{
	static const struct option options[] = {
		{ "config", required_argument, NULL, 'c' },
		{ "dry-run", no_argument, NULL, 'n' },
		{ "force", no_argument, NULL, 'f' },
		{ "json", no_argument, NULL, 'j' },
		{ "verbose", no_argument, NULL, 'v' },
		{ "quiet", no_argument, NULL, 'q' },
		{ "log-level", required_argument, NULL, 'L' },
		{ "help", no_argument, NULL, 'h' },
		{ "version", no_argument, NULL, 'V' },
		{ NULL, 0, NULL, 0 }
	};
	struct ds_config config;
	const char *config_path = DS_DEFAULT_CONFIG_PATH;
	const char *command;
	bool json = false;
	bool verbose = false;
	bool quiet = false;
	bool force = false;
	bool dry_run = false;
	bool level_overridden = false;
	ds_log_level level_override = DS_LOG_INFO;
	int option;

	while ((option = getopt_long(argc, argv, "c:nfjvqhVL:", options, NULL)) !=
	       -1) {
		switch (option) {
		case 'c':
			config_path = optarg;
			break;
		case 'n':
			dry_run = true;
			break;
		case 'f':
			force = true;
			break;
		case 'j':
			json = true;
			break;
		case 'v':
			verbose = true;
			break;
		case 'q':
			quiet = true;
			break;
		case 'L': {
			bool ok;
			level_override = ds_log_level_from_string(optarg, &ok);
			if (!ok) {
				fprintf(stderr, "invalid log level: %s\n", optarg);
				return 2;
			}
			level_overridden = true;
			break;
		}
		case 'h':
			usage(stdout);
			return 0;
		case 'V':
			printf("dynswap %s\n", DYNSWAP_VERSION);
			return 0;
		default:
			usage(stderr);
			return 2;
		}
	}

	if (optind >= argc) {
		usage(stderr);
		return 2;
	}
	command = argv[optind++];
	if (optind != argc) {
		fprintf(stderr, "unexpected argument: %s\n", argv[optind]);
		return 2;
	}

	if (ds_streq(command, "help")) {
		usage(stdout);
		return 0;
	}
	if (ds_streq(command, "version")) {
		printf("dynswap %s\n", DYNSWAP_VERSION);
		return 0;
	}

	if (load_configuration(&config, config_path) != 0)
		return 1;
	if (dry_run)
		config.dry_run = true;
	if (level_overridden)
		config.log_level = level_override;
	if (verbose)
		config.log_level = DS_LOG_DEBUG;
	if (quiet)
		config.log_level = DS_LOG_ERROR;
	ds_log_init(config.log_level, true);

	if (ds_streq(command, "run") || ds_streq(command, "daemon"))
		return ds_daemon_run(&config, config_path) == 0 ? 0 : 1;
	if (ds_streq(command, "status"))
		return ds_status_print(&config, json, verbose) == 0 ? 0 : 1;
	if (ds_streq(command, "plan"))
		return ds_plan_print(&config, json) == 0 ? 0 : 1;
	if (ds_streq(command, "files"))
		return ds_files_print(&config, json) == 0 ? 0 : 1;
	if (ds_streq(command, "check"))
		return ds_check_print(&config, config_path, json);
	if (ds_streq(command, "cleanup"))
		return ds_cleanup(&config, force) == 0 ? 0 : 1;
	if (ds_streq(command, "reload"))
		return ds_reload(&config) == 0 ? 0 : 1;

	fprintf(stderr, "unknown command: %s\n\n", command);
	usage(stderr);
	return 2;
}