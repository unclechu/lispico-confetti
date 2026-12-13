rec {
  commit = "a0e603f0187d9f628669c03ca93adfe6b4d800ee";
  hash = "sha256:17im665g2kpjymxmh7v6q4bj6k3sb30mc7qcjfkmnm6mikc3axmg";
  url = "https://github.com/unclechu/lispico/archive/${commit}.tar.gz";
  pin = builtins.fetchTarball { inherit url; sha256 = hash; };
}
