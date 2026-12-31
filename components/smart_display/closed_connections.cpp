// What closed_connections.h says, on lwIP's own list of connections. Its test: tests/test_closed_connections.cpp.
#include "closed_connections.h"
#include "esphome/core/defines.h"
#ifdef USE_ESP32
#include "esphome/core/helpers.h"
#include "esphome/core/log.h"
#include "lwip/ip_addr.h"
#include "lwip/priv/tcp_priv.h"

namespace closed_connections {
namespace {

Waiting waiting;
uint32_t looked_at = 0;

// Closed here (lwIP's sockets take their hands off: no argument, no error callback), and its goodbye not answered.
bool closed_unanswered(const tcp_pcb *p) {
  return p->callback_arg == nullptr && p->errf == nullptr &&
         (p->state == FIN_WAIT_1 || p->state == CLOSING || p->state == LAST_ACK);
}

Name name_of(const tcp_pcb *p) {
  uint32_t address = 0;
#if LWIP_IPV6
  if (IP_IS_V6(&p->remote_ip)) {
    for (const uint32_t part : ip_2_ip6(&p->remote_ip)->addr) address = address * 31 + part;
  } else
#endif
    address = ip_2_ip4(&p->remote_ip)->addr;
  return {address, p->remote_port, p->local_port};
}

}  // namespace

void tick(uint32_t now) {
  if (now - looked_at < EVERY_MS) return;
  looked_at = now;
  unsigned dropped = 0;
  {
    esphome::LwIPLock lock;  // the list and its connections are the network task's
    waiting.begin();
    for (tcp_pcb *p = tcp_active_pcbs; p != nullptr;) {
      tcp_pcb *next = p->next;  // tcp_abort frees this one, and calls nobody: errf is null
      if (closed_unanswered(p) && waiting.waited(name_of(p), p->lastack, now)) {
        tcp_abort(p);
        dropped++;
      }
      p = next;
    }
    waiting.end();
  }
  if (dropped > 0)
    ESP_LOGW("network", "Dropped %u closed connections that nobody answered for %u s", dropped,
             (unsigned) (GRACE_MS / 1000));
}

}  // namespace closed_connections
#else
namespace closed_connections {
void tick(uint32_t) {}
}  // namespace closed_connections
#endif
