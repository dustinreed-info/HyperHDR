// Disposable test fixture only. Both sockets bind to device loopback.
#include <arpa/inet.h>
#include <poll.h>
#include <unistd.h>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <algorithm>
#include <strings.h>

static int endpoint(int type, int port) {
  int fd = socket(AF_INET, type, 0);
  sockaddr_in addr{};
  addr.sin_family = AF_INET;
  addr.sin_port = htons(port);
  addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
  int reuse = 1;
  setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &reuse, sizeof(reuse));
  if (bind(fd, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) != 0) {
    perror("bind");
    exit(2);
  }
  return fd;
}

static double now() {
  timespec t{};
  clock_gettime(CLOCK_MONOTONIC, &t);
  return t.tv_sec + t.tv_nsec / 1e9;
}

// Count writes separately from reads so a handoff test cannot silently change state.
static void handle(int server, bool restore, int& configReads, int& writes) {
  int client = accept(server, nullptr, nullptr);
  if (client < 0) return;
  char data[4096]{};
  timeval limit{1,0};
  setsockopt(client,SOL_SOCKET,SO_RCVTIMEO,&limit,sizeof(limit));
  // A REST body can be split over several reads. Keep the fixture bounded and loopback only.
  size_t used = 0;
  while (used < sizeof(data) - 1) {
    const auto n = recv(client, data + used, sizeof(data) - used - 1, 0);
    if (n <= 0) break;
    used += n;
    const auto end = strstr(data, "\r\n\r\n");
    if (!end) continue;
    const auto length = strcasestr(data, "\r\nContent-Length:");
    const auto bytes = length && length < end ? strtoul(length + 17, nullptr, 10) : 0;
    if (bytes > used - size_t(end + 4 - data)) continue;
    const bool get = !strncmp(data,"GET ",4);
    const bool cfg = !strncmp(data,"GET /json/cfg ",14);
    if (cfg) ++configReads;
    if (!get) ++writes;
    if (restore && !strncmp(data, "PUT /json/state ", 16)) {
      printf("PUT %.*s\n", int(bytes), end + 4);
      fflush(stdout);
    }
    const char* body = cfg ? R"({"if":{"live":{"en":true,"timeout":25}}})" : get
      ? restore
        ? R"({"info":{"leds":{"count":146,"maxpwr":5000},"ver":"fixture","arch":"mock","wifi":{"signal":100}},"state":{"on":false,"bri":230,"transition":7,"bs":0,"ps":-1,"nl":{"on":false}}})"
        : R"({"info":{"leds":{"count":165,"maxpwr":0},"ver":"fixture","arch":"mock","wifi":{"signal":100}},"state":{"on":true}})"
      : R"({"success":true})";
    char reply[512];
    int len = snprintf(reply, sizeof(reply), "HTTP/1.1 200 OK\r\nContent-Type: application/json\r\nContent-Length: %zu\r\nConnection: close\r\n\r\n%s",strlen(body),body);
    send(client,reply,len,MSG_NOSIGNAL);
    break;
  }
  close(client);
}

int main(int argc, char** argv) {
  const bool handoff = argc == 2 && !strcmp(argv[1], "--handoff");
  const bool restore = handoff || (argc == 2 && !strcmp(argv[1], "--restore"));
  if (argc != 1 && !restore) return 2;
  const int payload = (restore ? 146 : 165) * 8;
  int web = endpoint(SOCK_STREAM,18080), udp = endpoint(SOCK_DGRAM,4048);
  if (listen(web,4) < 0) return 2;
  pollfd fds[] = {{web,POLLIN,0},{udp,POLLIN,0}};
  double deadline=now()+90, start=0, last=0;
  int frames=0, invalid=0, seq=0, gaps=0, changes=0, white=0;
  int configReads=0, writes=0, resumptions=0;
  unsigned char previous[1330]{};
  puts("Loopback receiver ready");
  fflush(stdout);
  while (now()<deadline) {
    if (poll(fds,2,200)<=0) continue;
    if (fds[0].revents&POLLIN) handle(web,restore,configReads,writes);
    if (!(fds[1].revents&POLLIN)) continue;
    unsigned char packet[2048];
    int n=recv(udp,packet,sizeof(packet),0);
    if (n!=payload+10 || packet[0]!=0x41 || packet[2]!=0x1c || packet[3]!=1 ||
        packet[4] || packet[5] || packet[6] || packet[7] || packet[8]!=payload/256 || packet[9]!=payload%256 ||
        !packet[1] || packet[1]>15) { ++invalid; continue; }
    if (!frames) { start=now(); deadline=start+(handoff ? 45 : 28); }
    if (frames && now()-last>2.5) ++resumptions;
    if (seq && packet[1]!=seq%15+1) ++gaps;
    seq=packet[1];
    if (memcmp(previous+10,packet+10,payload)) ++changes;
    for (int i=16; i<payload+10; i+=8) if (packet[i] || packet[i+1]) { ++white; break; }
    memcpy(previous,packet,n);
    ++frames;
    last=now();
  }
  printf("%d valid RGBW64, %d malformed, %d sequence gaps, %d changed payloads, %d with white, %.3f s, %.2f packets/s\n",
         frames,invalid,gaps,changes,white,last-start,frames>1?(frames-1)/(last-start):0);
  if (handoff) {
    printf("Handoff config reads %d, HTTP writes %d, resumptions after >2.5 s quiet %d\n",
           configReads, writes, resumptions);
    if (writes || !configReads || resumptions<2) return 1;
  }
  return frames>1 && changes>1 && white>0 && !invalid && !gaps ? 0 : 1;
}
