#ifndef DNS_SERVER_H
#define DNS_SERVER_H

#include "esp_err.h"

/**
 * Start a minimal captive-portal DNS server (UDP port 53) that resolves
 * all DNS A queries to the SoftAP IP address (192.168.4.1).
 */
esp_err_t dns_server_start(void);
void dns_server_stop(void);

#endif // DNS_SERVER_H
