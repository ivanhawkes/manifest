# The bundle (docs/host.md, "The distribution") as a Nix package: unpacked as it is, its programs'
# loader pointed at Nix's glibc, the one library they need, so it runs with no nix-ld. The content is
# found beside the programs, as in any bundle.
{
  stdenv,
  autoPatchelfHook,
  src,
}:

stdenv.mkDerivation {
  pname = "manifest";
  # manifest-<version>-<game tree's first 12>-linux-x86_64.tar.gz, after a store path's hash if fetched.
  version = builtins.elemAt (builtins.match ".*manifest-([^-]+-[0-9a-f]{12})-linux-x86_64.*" (baseNameOf src)) 0;
  inherit src;

  nativeBuildInputs = [ autoPatchelfHook ];
  dontConfigure = true;
  dontBuild = true;
  # Stripped already; their debug files are the debug tarball's.
  dontStrip = true;

  installPhase = ''
    runHook preInstall
    mkdir -p $out
    cp -r bin share $out/
    runHook postInstall
  '';
}
