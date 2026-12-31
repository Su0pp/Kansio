{
  description = "Kansio, a file manager";

  inputs.nixpkgs.url = "github:NixOS/nixpkgs/nixos-unstable";

  outputs =
    { self, nixpkgs }:
    let
      systems = [
        "x86_64-linux"
        "aarch64-linux"
      ];
      forAll = f: nixpkgs.lib.genAttrs systems (system: f nixpkgs.legacyPackages.${system});
    in
    {
      packages = forAll (pkgs: rec {
        kansio = pkgs.callPackage ./nix/package.nix { };
        default = kansio;
      });
      overlays.default = final: _: { kansio = final.callPackage ./nix/package.nix { }; };
      nixosModules.default = import ./nix/module.nix self;
      # Builds it and runs its tests: nix flake check
      checks = forAll (pkgs: {
        tests = (pkgs.callPackage ./nix/package.nix { }).override { withTests = true; };
      });
      devShells = forAll (pkgs: {
        default = pkgs.mkShell { inputsFrom = [ self.packages.${pkgs.stdenv.hostPlatform.system}.default ]; };
      });
      formatter = forAll (pkgs: pkgs.nixfmt);
    };
}
