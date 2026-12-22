/* SPDX-License-Identifier: MIT */
#include "notify.h"

#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>

static char notify_socket[sizeof(((struct sockaddr_un *)0)->sun_path)];
static bool notify_enabled;

void ds_notify_init(bool enabled)
{
	const char *socket_path = getenv("NOTIFY_SOCKET");

	notify_enabled = false;
	notify_socket[0] = '\0';
	if (!enabled || socket_path == NULL || *socket_path == '\0')
		return;
	if (strlen(socket_path) >= sizeof(notify_socket))
		return;
	strcpy(notify_socket, socket_path);
	notify_enabled = true;
}

bool ds_notify_available(void)
{
	return notify_enabled;
}

static void send_message(const char *message)
{
	struct sockaddr_un address;
	socklen_t address_length;
	int fd;

	if (!notify_enabled)
		return;
	memset(&address, 0, sizeof(address));
	address.sun_family = AF_UNIX;
	if (notify_socket[0] == '@') {
		size_t length = strlen(notify_socket + 1);
		address.sun_path[0] = '\0';
		if (length >= sizeof(address.sun_path) - 1)
			length = sizeof(address.sun_path) - 2;
		memcpy(address.sun_path + 1, notify_socket + 1, length);
		address_length = (socklen_t)(offsetof(struct sockaddr_un, sun_path) +
					     1 + length);
	} else {
		size_t length = strlen(notify_socket);
		if (length >= sizeof(address.sun_path))
			length = sizeof(address.sun_path) - 1;
		memcpy(address.sun_path, notify_socket, length);
		address_length = sizeof(address);
	}
	fd = socket(AF_UNIX, SOCK_DGRAM | SOCK_CLOEXEC, 0);
	if (fd < 0)
		return;
	(void)sendto(fd, message, strlen(message), MSG_NOSIGNAL,
		     (struct sockaddr *)&address, address_length);
	close(fd);
}

static void sanitize(char *destination, size_t size, const char *source)
{
	size_t index = 0;

	if (size == 0)
		return;
	while (source != NULL && *source != '\0' && index + 1 < size) {
		char current = *source++;
		if (current == '\n' || current == '\r')
			current = ' ';
		destination[index++] = current;
	}
	destination[index] = '\0';
}

void ds_notify_ready(const char *status)
{
	char clean[512];
	char message[640];

	sanitize(clean, sizeof(clean), status);
	if (clean[0] != '\0')
		snprintf(message, sizeof(message), "READY=1\nSTATUS=%s", clean);
	else
		snprintf(message, sizeof(message), "READY=1");
	send_message(message);
}

void ds_notify_status(const char *status)
{
	char clean[512];
	char message[640];

	sanitize(clean, sizeof(clean), status);
	snprintf(message, sizeof(message), "STATUS=%s", clean);
	send_message(message);
}

void ds_notify_stopping(void)
{
	send_message("STOPPING=1");
}