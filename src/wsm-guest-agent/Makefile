CC = clang
CFLAGS = -O2 -Wall -fobjc-arc
FRAMEWORKS = -framework Foundation -framework AppKit -framework CoreGraphics

all: wsm-guest-agent

wsm-guest-agent: wsm_guest_agent.m
	$(CC) $(CFLAGS) wsm_guest_agent.m -o wsm-guest-agent $(FRAMEWORKS)

clean:
	rm -f wsm-guest-agent
