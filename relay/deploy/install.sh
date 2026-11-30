#!/bin/bash
# Turns a fresh Ubuntu server into a Workshop Maps 2.0 room relay. Safe to run more than once.
#
# When creating the server, paste these two lines into the "user data" / startup script box:
#
#   #!/bin/bash
#   curl -fsSL https://raw.githubusercontent.com/unicornbabytxt/workshop-maps-2/main/relay/deploy/install.sh | bash
#
# What it sets up:
#   - the relay as a service that starts on boot and restarts if it ever stops
#   - an hourly check for a newer relay build, which waits until no rooms are open. The relay itself always
#     runs as an unprivileged user, including the one time the updater asks it a question
#   - a firewall that only lets the relay's ports in. Remote login (SSH) is closed completely.
#     Nothing on the server is worth saving, so if it ever misbehaves, delete it and make a new one.
set -euo pipefail

REPO="unicornbabytxt/workshop-maps-2"
DIR=/opt/wm2-relay

id -u wm2relay >/dev/null 2>&1 || useradd --system --no-create-home --shell /usr/sbin/nologin wm2relay
install -d -m 755 "$DIR"

curl -fsSL --retry 5 -o "$DIR/update.sh" "https://raw.githubusercontent.com/$REPO/main/relay/deploy/update.sh"
chmod 755 "$DIR/update.sh"

cat > /etc/systemd/system/wm2-relay.service <<'UNIT'
[Unit]
Description=Workshop Maps 2.0 room relay
After=network-online.target
Wants=network-online.target

[Service]
User=wm2relay
ExecStart=/opt/wm2-relay/wm2-relay
Restart=always
RestartSec=2
NoNewPrivileges=true
ProtectSystem=strict
ProtectHome=true
PrivateTmp=true
PrivateDevices=true
ProtectKernelTunables=true
ProtectControlGroups=true
MemoryMax=256M

[Install]
WantedBy=multi-user.target
UNIT

cat > /etc/systemd/system/wm2-relay-update.service <<'UNIT'
[Unit]
Description=Check for a newer Workshop Maps 2.0 relay build
After=network-online.target
Wants=network-online.target

[Service]
Type=oneshot
# Pick up the newest copy of the update script first. A copy that didn't arrive whole is thrown away.
ExecStartPre=-/usr/bin/curl -fsSL --retry 2 -o /opt/wm2-relay/update.sh.new https://raw.githubusercontent.com/unicornbabytxt/workshop-maps-2/main/relay/deploy/update.sh
ExecStartPre=-/bin/bash -c 'cd /opt/wm2-relay && test -s update.sh.new && bash -n update.sh.new && chmod 755 update.sh.new && mv -f update.sh.new update.sh'
ExecStart=/opt/wm2-relay/update.sh
UNIT

cat > /etc/systemd/system/wm2-relay-update.timer <<'UNIT'
[Unit]
Description=Hourly check for a newer Workshop Maps 2.0 relay build

[Timer]
OnBootSec=5min
OnUnitActiveSec=1h
RandomizedDelaySec=5min

[Install]
WantedBy=timers.target
UNIT

# Security updates install themselves, and the server restarts for them at 5am Eastern when it has to.
cat > /etc/apt/apt.conf.d/52wm2-reboot <<'CONF'
Unattended-Upgrade::Automatic-Reboot "true";
Unattended-Upgrade::Automatic-Reboot-Time "10:00";
CONF

# Only the relay's ports get in.
if command -v ufw >/dev/null 2>&1; then
	ufw --force reset >/dev/null
	ufw default deny incoming >/dev/null
	ufw default allow outgoing >/dev/null
	ufw allow 7700:7900/udp >/dev/null
	ufw --force enable >/dev/null
fi

# Belt and braces: no password logins even if the firewall is ever opened up.
if [ -d /etc/ssh/sshd_config.d ]; then
	printf 'PasswordAuthentication no\nKbdInteractiveAuthentication no\n' > /etc/ssh/sshd_config.d/00-wm2-relay.conf
	systemctl reload ssh 2>/dev/null || systemctl reload sshd 2>/dev/null || true
fi

# First download. If GitHub can't be reached right now, the hourly check picks it up later.
for attempt in 1 2 3 4 5 6; do
	"$DIR/update.sh" && break
	sleep 30
done

systemctl daemon-reload
systemctl enable wm2-relay.service wm2-relay-update.timer
systemctl start wm2-relay-update.timer || true
systemctl start wm2-relay.service || true

echo "wm2-relay is set up."
