# programs.kansio for NixOS: the package, and what it needs from the system.
self:
{
  config,
  lib,
  pkgs,
  ...
}:

let
  cfg = config.programs.kansio;
in
{
  options.programs.kansio = {
    enable = lib.mkEnableOption "Kansio, a file manager";

    package = lib.mkOption {
      type = lib.types.package;
      default = self.packages.${pkgs.stdenv.hostPlatform.system}.default;
      defaultText = lib.literalExpression "kansio.packages.\${system}.default";
      description = "The Kansio package to use.";
    };

    filePicker.enable = lib.mkEnableOption "Kansio as the open and save dialog of other apps";

    filePicker.desktops = lib.mkOption {
      type = lib.types.listOf lib.types.str;
      default = [ "hyprland" ];
      example = [
        "hyprland"
        "niri"
      ];
      description = "The desktops to use the file picker on: $XDG_CURRENT_DESKTOP in lowercase.";
    };
  };

  config = lib.mkIf cfg.enable (
    lib.mkMerge [
      {
        environment.systemPackages = [ cfg.package ];
        # USB sticks and other drives; the password prompt for encrypted ones is Kansio's own
        services.udisks2.enable = lib.mkDefault true;
        # Phones, cameras and network shares
        services.gvfs.enable = lib.mkDefault true;
        # Changing permissions of files that belong to someone else
        security.polkit.enable = lib.mkDefault true;
      }
      (lib.mkIf cfg.filePicker.enable {
        xdg.portal = {
          enable = true;
          extraPortals = [ cfg.package ];
          # This replaces the desktop's own list, so everything else is said here as well.
          config = lib.genAttrs cfg.filePicker.desktops (desktop: {
            default = lib.mkDefault (
              if desktop == "niri" then
                [
                  "gnome"
                  "gtk"
                ]
              else
                [
                  desktop
                  "gtk"
                ]
            );
            "org.freedesktop.impl.portal.FileChooser" = [ "kansio" ];
          });
        };
      })
    ]
  );
}
