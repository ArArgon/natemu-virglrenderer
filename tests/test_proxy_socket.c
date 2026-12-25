/*
 * SPDX-License-Identifier: MIT
 */

/* What the proxy, which runs inside the VMM, does with a reply of a render server that
 * does not follow the protocol: it refuses it, keeps no descriptor and ends the connection.
 */

#include <arpa/inet.h>
#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>

#include "proxy/proxy_socket.h"

#define REPLY "a reply"

static int failures;

#define CHECK(cond)                                                                      \
   do {                                                                                  \
      if (!(cond)) {                                                                     \
         fprintf(stderr, "%s: failed: %s\n", name, #cond);                               \
         failures++;                                                                     \
      }                                                                                  \
   } while (0)

static int
count_fds(void)
{
   int count = 0;
   for (int fd = 0; fd < 256; fd++)
      count += fcntl(fd, F_GETFD) >= 0;
   return count;
}

static void
send_part(int socket, const void *data, size_t size, int fd_count)
{
   char control[CMSG_SPACE(sizeof(int) * 2)] = { 0 };
   struct msghdr msg = {
      .msg_iov = &(struct iovec){ .iov_base = (void *)data, .iov_len = size },
      .msg_iovlen = 1,
   };
   if (fd_count) {
      const int fds[2] = { STDERR_FILENO, STDERR_FILENO };
      msg.msg_control = control;
      msg.msg_controllen = CMSG_SPACE(sizeof(int) * fd_count);
      struct cmsghdr *cmsg = CMSG_FIRSTHDR(&msg);
      cmsg->cmsg_level = SOL_SOCKET;
      cmsg->cmsg_type = SCM_RIGHTS;
      cmsg->cmsg_len = CMSG_LEN(sizeof(int) * fd_count);
      memcpy(CMSG_DATA(cmsg), fds, sizeof(int) * fd_count);
   }
   if (sendmsg(socket, &msg, 0) != (ssize_t)size) {
      perror("sendmsg");
      failures++;
   }
}

/* A reply with header_fds descriptors on its header and body_fds on its body.  On macOS
 * the two are messages of a stream; elsewhere there is no header, and body_fds count.
 */
static void
test_reply(const char *name, int header_fds, int body_fds, uint32_t length, size_t body,
           int max_fds, bool expected)
{
   const int before = count_fds();
   int pair[2];
   if (!proxy_socket_pair(pair)) {
      failures++;
      return;
   }
#ifdef __APPLE__
   const uint32_t header = htonl(length);
   send_part(pair[1], &header, sizeof(header), header_fds);
   if (body)
      send_part(pair[1], REPLY, body, body_fds);
#else
   send_part(pair[1], REPLY, body, header_fds + body_fds);
#endif
   if (body < sizeof(REPLY))
      shutdown(pair[1], SHUT_WR);

   struct proxy_socket socket;
   proxy_socket_init(&socket, pair[0]);
   char reply[sizeof(REPLY)] = { 0 };
   int fds[2] = { -1, -1 };
   int fd_count = 0;
   const bool ok = max_fds ? proxy_socket_receive_reply_with_fds(&socket, reply, sizeof(reply),
                                                                 fds, max_fds, &fd_count)
                           : proxy_socket_receive_reply(&socket, reply, sizeof(reply));
   CHECK(ok == expected);
   if (ok) {
      CHECK(!memcmp(reply, REPLY, sizeof(reply)));
      CHECK(fd_count == header_fds);
      for (int i = 0; i < fd_count; i++)
         close(fds[i]);
   } else if (body == sizeof(REPLY)) {
      CHECK(!proxy_socket_send_request(&socket, REPLY, sizeof(REPLY)));
   }

   proxy_socket_fini(&socket);
   close(pair[1]);
   CHECK(count_fds() == before);
}

int
main(void)
{
   const size_t size = sizeof(REPLY);

   test_reply("no descriptor", 0, 0, size, size, 1, true);
   test_reply("one descriptor", 1, 0, size, size, 1, true);
   test_reply("too many descriptors", 2, 0, size, size, 1, false);
   test_reply("a descriptor nobody asked for", 1, 0, size, size, 0, false);
   test_reply("a short reply", 1, 0, size, size - 1, 1, false);
#ifdef __APPLE__
   test_reply("descriptors with both messages", 1, 1, size, size, 1, false);
   test_reply("a descriptor with the second message", 0, 1, size, size, 1, false);
   test_reply("a wrong length", 1, 0, size + 1, size, 1, false);
   test_reply("a header only", 1, 0, size, 0, 1, false);
#endif

   if (!failures)
      printf("ok\n");
   return failures != 0;
}
