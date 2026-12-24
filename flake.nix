{
  description = "The dev flake for cheddar, a theme loader for cheese";

  inputs = {
    nixpkgs.url = "github:nixos/nixpkgs?ref=nixos-unstable";
    htils.url = "github:h4rldev/htils";
    cheese.url = "git+https://codeberg.org/h4rl/cheese";
    bread.follows = "cheese/bread";
    butter.follows = "cheese/butter";
    conjure.url = "git+https://codeberg.org/h4rl/conjure";
  };

  outputs = {
    self, nixpkgs, htils, cheese, bread, butter, conjure
  }: let
    systems = ["x86_64-linux" "aarch64-linux" "aarch64-darwin"];
    forAllSystems = f: nixpkgs.lib.genAttrs systems (system: f (import nixpkgs {inherit system;}));
  in {
    devShells = forAllSystems (pkgs: let
      system = pkgs.stdenv.hostPlatform.system;
    in {
      default = pkgs.mkShell {
        name = "cheese-dev";

        buildInputs = with pkgs; [
          gcc
          mold
          pkg-config
          htils.packages.${system}.htils-threadsafe
          htils.packages.${system}.htils-debug-threadsafe
          cheese.packages.${system}.cheese
          cheese.packages.${system}.cheese-debug

          bread.packages.${system}.bread-wayland-release
          bread.packages.${system}.bread-wayland-debug
          bread.packages.${system}.bread-x11-release
          bread.packages.${system}.bread-x11-debug
          butter.packages.${system}.butter-wayland-release
          butter.packages.${system}.butter-wayland-debug
          butter.packages.${system}.butter-x11-release
          butter.packages.${system}.butter-x11-debug

          vulkan-headers
          vulkan-validation-layers
          vulkan-loader
          libxcb-wm
          libxcb-cursor
          libxcb
          libxkbcommon
          wayland

          harfbuzz
          freetype
          fribidi
        ];

        packages = with pkgs; [
          clang-tools
          pandoc
          doxygen
          conjure.packages.${system}.default
        ];

        shellHook = ''
          export VK_LAYER_PATH="${pkgs.vulkan-validation-layers}/share/vulkan/explicit_layer.d''${VK_LAYER_PATH:+:}$VK_LAYER_PATH"
          export LD_LIBRARY_PATH="${pkgs.vulkan-loader}/lib''${LD_LIBRARY_PATH:+:}$LD_LIBRARY_PATH"
        '';
      };
    });
  };
}
