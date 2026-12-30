{
  description = "Fujimod: the compilers that build the camera mods";

  # GCC 4 builds on this older, separately pinned set.
  inputs.nixpkgs.url = "github:NixOS/nixpkgs/50ab793786d9de88ee30ec4e4c24fb4236fc2674";
  inputs.development.url = "github:NixOS/nixpkgs/nixpkgs-unstable";

  outputs = { nixpkgs, development, ... }: {
    packages = development.lib.genAttrs [ "x86_64-linux" "aarch64-linux" ] (system:
      import ./decomp/toolchain/linux {
        pkgs = import nixpkgs { inherit system; };
        hostTools = import development { inherit system; };
      });
  };
}
