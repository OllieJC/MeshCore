#pragma once

#if defined(ETHERNET_USE_RAK13800)
#include <helpers/nrf52/EthernetCLI.h>
#include <helpers/NetworkSetting.h>
#elif defined(ETHERNET_ENABLED)
#include <helpers/ethernet/ESP32EthernetCLI.h>
#ifndef ETHERNET_TCP_PORT
#define ETHERNET_TCP_PORT 5000
#endif
static ESP32EthernetCLI ethernet_cli(ETHERNET_TCP_PORT);
#endif

#ifdef ETHERNET_ENABLED
inline void startEthernetConsole() {
#ifdef ETHERNET_USE_RAK13800
  if (bootEthernet().active) ethernet_start_task();
#endif
}

template<size_t capacity, class Node>
void pollEthernetConsole(Node& node) {
  static char command[capacity];
#ifdef ETHERNET_USE_RAK13800
  ethernet_loop_maintain();
  if (!ethernet_read_line(command, sizeof(command))) return;
#else
  if (!ethernet_cli.readCommand(command, sizeof(command), node.getNodePrefs()->password)) return;
#endif
  char reply[160] = {};
  node.handleCommand(0, command, reply);
#ifdef ETHERNET_USE_RAK13800
  ethernet_send_reply(reply);
#else
  ethernet_cli.sendReply(reply);
#endif
  command[0] = 0;
}
#endif
