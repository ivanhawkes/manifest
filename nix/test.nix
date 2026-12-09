# The module on a NixOS machine booted in a VM (scripts/test-nixos.sh): the key and a token made, the
# server served and stopped, its backup copied to a second disk and the copy restored at the stop's step;
# and a /join signed as Discord signs one answered with a new player's token by the Discord endpoint, which
# sees the accounts and nothing else of the server's.
{
  pkgs,
  module,
  bundle,
}:

let
  # The application's key pair: its secret, a fixed test seed (1, 2, ... 32), signs as Discord would.
  seed = "0102030405060708090a0b0c0d0e0f101112131415161718191a1b1c1d1e1f20";
  publicKey = "79b5562e8fe654f94078b112e8a98ba7901f853ae695bed7e0e3910bad049664";
  guild = "290926798626357999";
  role = "539082325061836999";
  join = pkgs.writeText "join.py" ''
    import json, time, urllib.request
    import nacl.signing

    body = json.dumps({
        "type": 2, "guild_id": "${guild}",
        "member": {"user": {"id": "53908232506183680", "username": "ada.l"}, "roles": ["${role}"]},
        "data": {"name": "join", "options": [{"type": 3, "name": "email", "value": "ada@example.org"}]},
    })
    timestamp = str(int(time.time()))
    signature = nacl.signing.SigningKey(bytes.fromhex("${seed}")).sign((timestamp + body).encode()).signature
    request = urllib.request.Request(
        "http://127.0.0.1:47721/interactions", data=body.encode(),
        headers={"X-Signature-Ed25519": signature.hex(), "X-Signature-Timestamp": timestamp},
    )
    print(urllib.request.urlopen(request).read().decode())
  '';
in
pkgs.testers.runNixOSTest {
  name = "manifest-service";

  nodes.server = {
    imports = [ module ];
    services.manifest = {
      enable = true;
      inherit bundle;
      openFirewall = true;
      backupCopy = "/mnt/copies";
      discord = {
        enable = true;
        settings = { inherit publicKey guild role; };
      };
    };
    environment.systemPackages = [ (pkgs.python3.withPackages (p: [ p.pynacl ])) ];
    virtualisation.memorySize = 2048;
    virtualisation.emptyDiskImages = [ 256 ];
    virtualisation.fileSystems."/mnt/copies" = {
      device = "/dev/vdb";
      fsType = "ext4";
      autoFormat = true;
    };
  };

  testScript = ''
    as_manifest = "runuser -u manifest -- env HOME=/var/lib/manifest "

    server.wait_for_unit("multi-user.target")
    # It waits for its key and tokens, rather than fail.
    server.fail("systemctl is-active manifest")
    server.succeed(as_manifest + "manifest-token --key /var/lib/manifest/server-key key")
    server.succeed(as_manifest + "manifest-token --tokens /var/lib/manifest/accounts/tokens issue administrator Operator")
    server.succeed("chown manifest:manifest /mnt/copies")
    server.succeed("systemctl start manifest")
    server.wait_until_succeeds("journalctl --namespace=manifest -u manifest | grep -q 'serving on 0.0.0.0:47720'")

    server.succeed("systemctl stop manifest")
    server.wait_until_succeeds("journalctl --namespace=manifest -u manifest | grep -q 'stopping at step'")
    stopped = server.succeed(
        "journalctl --namespace=manifest -u manifest | sed -nE 's/.*stopping at step ([0-9]+), batch.*/\\1/p'"
    ).strip()
    assert stopped, "the server did not stop cleanly"

    server.succeed("systemctl start manifest-backup-copy")
    copied = server.succeed("ls -d /mnt/copies/*/*").strip()
    restored = server.succeed(
        as_manifest + f"manifest --scenario trading --restore {copied} --world /var/lib/manifest/restored 2>&1"
    )
    assert f"step {stopped}, into" in restored, restored

    # The endpoint, once there are accounts: a signed /join makes ada.l's, linked to her Discord ID.
    server.succeed("systemctl start manifest-discord")
    server.wait_until_succeeds(
        "journalctl --namespace=manifest -u manifest-discord | grep -q 'listening on 127.0.0.1 port 47721'"
    )
    reply = server.succeed("python3 ${join}")
    assert '"flags":64' in reply and "Your Manifest token" in reply, reply
    listed = server.succeed(as_manifest + "manifest-token --tokens /var/lib/manifest/accounts/tokens list")
    assert "principal ada.l player ada@example.org (discord 53908232506183680)" in listed, listed
    # What it sees of the state directory is the accounts alone.
    pid = server.succeed("systemctl show -p MainPID --value manifest-discord").strip()
    seen = server.succeed(f"ls -A /proc/{pid}/root/var/lib/manifest").split()
    assert seen == ["accounts"], seen
    hidden = server.succeed(f"ls -A /proc/{pid}/root/var/log/manifest").split()
    assert hidden == [], hidden
    server.succeed("systemctl is-active manifest-discord")

    server.succeed("test -e /etc/systemd/journald@manifest.conf")
    server.succeed("systemctl list-timers manifest-backup-copy | grep -q manifest-backup-copy")
  '';
}
