rec {
  commit = "5743bd5b9a7c2fded4d81de9b9de86d96117fdc0";
  hash = "sha256:1kralsmlbfl0rgwhhxkg5gl6m1dibq97v77ybkxk9rdvj65fji2s";
  url = "https://github.com/unclechu/lispico/archive/${commit}.tar.gz";
  pin = builtins.fetchTarball { inherit url; sha256 = hash; };
}
