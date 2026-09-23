{
  description = "Water level control with an Arduino";

  inputs = {
    nixpkgs.url = "github:nixos/nixpkgs/nixos-unstable";

    flake-parts.url = "github:hercules-ci/flake-parts";
    treefmt-nix.url = "github:numtide/treefmt-nix";
    git-hooks-nix.url = "github:cachix/git-hooks.nix";
    github-actions-nix.url = "github:synapdeck/github-actions-nix";
  };

  outputs =
    inputs@{ flake-parts, ... }:
    flake-parts.lib.mkFlake { inherit inputs; } (
      top@{
        self,
        ...
      }:
      {
        imports = [
          inputs.treefmt-nix.flakeModule
          inputs.git-hooks-nix.flakeModule
          inputs.github-actions-nix.flakeModule
        ];

        flake = {
          # Put your original flake attributes here.
        };
        systems = [
          # systems for which you want to build the `perSystem` attributes
          "x86_64-linux"
        ];
        perSystem =
          {
            config,
            pkgs,
            lib,
            system,
            ...
          }:
          let
            editorconfigFile = pkgs.writeText "editorconfig" ''
              root = true

              [*]
              charset = utf-8
              trim_trailing_whitespace = true
              end_of_line = lf
              insert_final_newline = true

              # Tab indentation (no size specified)
              [Makefile]
              indent_style = tab

              [*.{c,h,cpp,hpp}]
              indent_size = 2
              indent_style = space

              [*.nix]
              indent_style = space
              indent_size = ${toString config.treefmt.programs.nixfmt.indent}
            '';
          in
          rec {

            # githubActions = {
            #   enable = true;
            #   workflows."typst_build" = {
            #     name = "Build Typst document";
            #     on = [
            #       "pull_request"
            #       "workflow_dispatch"
            #     ];
            #     jobs.build = {
            #       runsOn = "ubuntu-latest";
            #       steps = [
            #         { uses = "actions/checkout@v7"; }
            #         { uses = "nixbuild/nix-quick-install-action@v35"; }
            #         {
            #           name = "Build";
            #           run = "nix build .#default -L";
            #         }
            #         {
            #           uses = "actions/upload-artifact@v7";
            #           with_ = {
            #             name = "main.pdf";
            #             path = "result/main.pdf";
            #           };
            #         }
            #       ];
            #     };
            #   };
            # };

            pre-commit.settings = {
              enable = true;
              hooks = {
                check-case-conflicts.enable = true;

                treefmt = {
                  enable = true;
                };
              };
            };

            treefmt = {
              programs = {
                clang-format = {
                  enable = true;
                };

                nixfmt = {
                  enable = true;
                  indent = 2;
                };
              };
            };

            devShells.default = pkgs.mkShell {

              packages = with pkgs; [
                # Formatters
                config.treefmt.programs.nixfmt.package
                config.treefmt.programs.clang-format.package

                platformio

                ((pkgs.octave.override { enableQt = true; }).withPackages (
                  p: with p; [
                    optim
                    datatypes
                  ]
                ))
              ];

              shellHook =
                "\n"
                + ''
                  cp -f ${editorconfigFile} .editorconfig
                ''
                + config.pre-commit.shellHook;
            };
          };
      }
    );
}
