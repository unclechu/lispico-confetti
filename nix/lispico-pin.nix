rec {
  commit = "cdb6abad80837b5ef2a707faa2cdcfae12d2b712";
  hash = "sha256:03yjcixb404pil8a0g9256q361pbfxiwv1wy10m8avxfnkns36yl";
  url = "https://github.com/unclechu/lispico/archive/${commit}.tar.gz";
  pin = builtins.fetchTarball { inherit url; sha256 = hash; };
}
