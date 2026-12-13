#ifndef RX_WEB_H
#define RX_WEB_H

class AsyncWebServer;

// Browser receiver: /rx page plus the /ws WebSocket that carries receiver
// audio (GPIO11), status, decoder results, and remote commands.
void rxWebInit(AsyncWebServer &server);

// Runs on the main loop: applies queued remote commands and publishes status.
// Returns true when the display needs a redraw.
bool rxWebTick();

// Number of /rx pages connected
int rxWebClients();

// Broadcast a JSON text message to every connected browser.
void rxWebBroadcast(const char *json);

#endif
