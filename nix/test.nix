# The module on a NixOS machine booted in a VM (scripts/test-nixos.sh): the key and a token made, the
# server served and stopped, its backup copied to a second disk and the copy restored at the stop's step.
{
  pkgs,
  module,
  bundle,
}:

pkgs.testers.runNixOSTest {
  name = "manifest-service";

  nodes.server = {
    imports = [ module ];
    services.manifest = {
      enable = true;
      inherit bundle;
      openFirewall = true;
      backupCopy = "/mnt/copies";
    };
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
    server.succeed(as_manifest + "manifest-token --tokens /var/lib/manifest/tokens issue administrator Operator")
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

    server.succeed("test -e /etc/systemd/journald@manifest.conf")
    server.succeed("systemctl list-timers manifest-backup-copy | grep -q manifest-backup-copy")
  '';
}
