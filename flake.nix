# The dedicated server for NixOS (docs/server.md, "Host it on NixOS"): its module, the bundle as a
# package, and the module's test in a VM. The development shell is devenv's, not this.
{
  description = "Manifest's dedicated server on NixOS";

  # The nixpkgs devenv.lock's devenv-nixpkgs is built from.
  inputs.nixpkgs.url = "github:NixOS/nixpkgs/674a2028661e550a97400c1cc992b9cca9a668a1";

  outputs =
    { self, nixpkgs }:
    let
      pkgs = nixpkgs.legacyPackages.x86_64-linux;
    in
    {
      nixosModules.default = ./nix/module.nix;

      lib = {
        # The bundle's tarball as a package.
        package = src: pkgs.callPackage ./nix/package.nix { inherit src; };
        test =
          bundle:
          import ./nix/test.nix {
            inherit pkgs bundle;
            module = self.nixosModules.default;
          };
      };
    };
}
