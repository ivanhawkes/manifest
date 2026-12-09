# services.manifest: the dedicated server on NixOS, run as the bundle's own systemd units run it
# (docs/server.md, "Host it on NixOS"), its accounts and key in its state directory, since the server
# writes the token file: the accounts in a directory of their own, which the Discord endpoint is given
# and nothing else of the server's.
{
  config,
  lib,
  pkgs,
  ...
}:

let
  cfg = config.services.manifest;
  yaml = pkgs.formats.yaml { };
  state = "/var/lib/manifest";
  accounts = "${state}/accounts";
  tokens = "${accounts}/tokens";

  # The sandbox both services run in, as in source/apps/manifest/service.
  hardening = {
    User = "manifest";
    Group = "manifest";
    NoNewPrivileges = true;
    ProtectSystem = "strict";
    ProtectHome = true;
    PrivateTmp = true;
    PrivateDevices = true;
    ProtectKernelTunables = true;
    ProtectKernelModules = true;
    ProtectKernelLogs = true;
    ProtectControlGroups = true;
    ProtectClock = true;
    ProtectHostname = true;
    ProtectProc = "invisible";
    RestrictNamespaces = true;
    RestrictRealtime = true;
    RestrictSUIDSGID = true;
    LockPersonality = true;
    SystemCallArchitectures = "native";
    CapabilityBoundingSet = "";
    UMask = "0077";
  };
in
{
  options.services.manifest = {
    enable = lib.mkEnableOption "the Manifest dedicated server";

    bundle = lib.mkOption {
      type = lib.types.path;
      description = "The bundle's tarball, manifest-<version>-<tree>-linux-x86_64.tar.gz.";
    };

    package = lib.mkOption {
      type = lib.types.package;
      default = pkgs.callPackage ./package.nix { src = cfg.bundle; };
      defaultText = lib.literalExpression "pkgs.callPackage ./package.nix { src = cfg.bundle; }";
      description = "The bundle as a package.";
    };

    scenario = lib.mkOption {
      type = lib.types.str;
      default = "trading";
      description = "The scenario a new world starts from.";
    };

    settings = lib.mkOption {
      inherit (yaml) type;
      default = { };
      description = "The server's settings file (docs/server.md, \"The settings file\"), version 1.";
    };

    openFirewall = lib.mkOption {
      type = lib.types.bool;
      default = false;
      description = "Open the settings' UDP port.";
    };

    discord = {
      enable = lib.mkEnableOption "Discord's /join for the server's players, behind a reverse proxy that gives it HTTPS";

      settings = lib.mkOption {
        inherit (yaml) type;
        default = { };
        example = {
          publicKey = "<the application's public key>";
          guild = "<the Discord server's ID>";
          role = "<the player role's ID>";
          address = "192.168.1.10";
          proxy = "192.168.1.1";
        };
        description = "The endpoint's settings file (docs/server.md, \"Join from Discord\"), version 1.";
      };

      allowFrom = lib.mkOption {
        type = lib.types.listOf lib.types.str;
        default = [ "localhost" ];
        example = [ "192.168.1.1" ];
        description = "The addresses the endpoint answers, the reverse proxy's: systemd's IPAddressAllow.";
      };
    };

    backupCopy = lib.mkOption {
      type = lib.types.nullOr lib.types.str;
      default = null;
      example = "/mnt/manifest-copies";
      description = "Where another machine's disk is mounted, owned by manifest, for a daily copy of the newest backup, kept 30 days.";
    };
  };

  config = lib.mkIf cfg.enable {
    services.manifest.settings = {
      version = 1;
      address = lib.mkDefault "0.0.0.0";
      port = lib.mkDefault 47720;
    };

    users.users.manifest = {
      isSystemUser = true;
      group = "manifest";
      home = state;
    };
    users.groups.manifest = { };

    # Made at boot, so that the key and the first token can be made before the server first starts.
    systemd.tmpfiles.rules = [
      "d ${state} 0700 manifest manifest -"
      "d ${accounts} 0700 manifest manifest -"
    ];
    environment.systemPackages = [ cfg.package ];
    networking.firewall.allowedUDPPorts = lib.mkIf cfg.openFirewall [ cfg.settings.port ];

    # The log names players' addresses, so it is kept 14 days.
    environment.etc."systemd/journald@manifest.conf".text = builtins.readFile (
      ../source/apps/manifest/service + "/journald@manifest.conf"
    );

    systemd.services.manifest = {
      description = "Manifest dedicated server";
      wantedBy = [ "multi-user.target" ];
      wants = [ "network-online.target" ];
      after = [ "network-online.target" ];
      # Waits, rather than fails, until the operator has made them.
      unitConfig.ConditionPathExists = [
        tokens
        "${state}/server-key"
      ];
      environment = {
        HOME = state;
        XDG_DATA_HOME = "/var/lib";
        XDG_STATE_HOME = "/var/log";
      };
      serviceConfig = hardening // {
        Type = "exec";
        ExecStart = lib.escapeShellArgs [
          "${cfg.package}/bin/manifest"
          "--scenario"
          cfg.scenario
          "--serve"
          "--tokens"
          tokens
          "--key"
          "${state}/server-key"
          "--settings"
          (yaml.generate "server.yaml" cfg.settings)
        ];
        Restart = "on-failure";
        RestartSec = "10s";
        StateDirectory = "manifest";
        StateDirectoryMode = "0700";
        LogsDirectory = "manifest";
        LogsDirectoryMode = "0700";
        LogNamespace = "manifest";
        RestrictAddressFamilies = [
          "AF_INET"
          "AF_INET6"
          "AF_UNIX"
        ];
      };
    };

    services.manifest.discord.settings.version = 1;

    # It sees the accounts and its settings alone: not the server's key, world, backups or crash reports.
    systemd.services.manifest-discord = lib.mkIf cfg.discord.enable {
      description = "Manifest's Discord endpoint";
      wantedBy = [ "multi-user.target" ];
      wants = [ "network-online.target" ];
      after = [ "network-online.target" ];
      unitConfig.ConditionPathExists = [ tokens ];
      serviceConfig = hardening // {
        Type = "exec";
        ExecStart = lib.escapeShellArgs [
          "${cfg.package}/bin/manifest-discord"
          "--settings"
          (yaml.generate "discord.yaml" cfg.discord.settings)
          "--tokens"
          tokens
        ];
        Restart = "on-failure";
        RestartSec = "10s";
        TemporaryFileSystem = "${state}:ro";
        BindPaths = [ accounts ];
        InaccessiblePaths = [ "-/var/log/manifest" ];
        LogNamespace = "manifest";
        IPAddressDeny = "any";
        IPAddressAllow = cfg.discord.allowFrom;
        RestrictAddressFamilies = [
          "AF_INET"
          "AF_INET6"
        ];
        SystemCallFilter = [
          "@system-service"
          "~@privileged @resources"
        ];
        SystemCallErrorNumber = "EPERM";
        MemoryDenyWriteExecute = true;
        MemoryMax = "128M";
        TasksMax = 32;
        LimitNOFILE = 64;
        PrivateUsers = true;
        PrivateIPC = true;
        ProcSubset = "pid";
        RemoveIPC = true;
        KeyringMode = "private";
        AmbientCapabilities = "";
      };
    };

    systemd.services.manifest-backup-copy = lib.mkIf (cfg.backupCopy != null) {
      description = "Copy of the Manifest server's newest backup to ${cfg.backupCopy}";
      unitConfig.AssertPathIsMountPoint = cfg.backupCopy;
      path = [
        pkgs.coreutils
        pkgs.findutils
      ];
      serviceConfig = hardening // {
        Type = "oneshot";
        ExecStart = lib.escapeShellArgs [
          "${cfg.package}/bin/manifest-backup-copy"
          "${state}/backups"
          cfg.backupCopy
        ];
        ReadWritePaths = [ cfg.backupCopy ];
        PrivateNetwork = true;
        RestrictAddressFamilies = [ "AF_UNIX" ];
      };
    };

    systemd.timers.manifest-backup-copy = lib.mkIf (cfg.backupCopy != null) {
      wantedBy = [ "timers.target" ];
      timerConfig = {
        OnCalendar = "daily";
        Persistent = true;
        RandomizedDelaySec = "30min";
      };
    };
  };
}
