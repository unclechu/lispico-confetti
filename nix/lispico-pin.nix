rec {
  commit = "48e19901c05a1df90f668a193c33b8a6d8f223d6";
  hash = "sha256:0wxm7zw4h3x35bif8rafw2w43lifjyfaw5m5hd2jqnmj06n3yydp";
  url = "https://github.com/unclechu/lispico/archive/${commit}.tar.gz";
  pin = builtins.fetchTarball { inherit url; sha256 = hash; };
}
