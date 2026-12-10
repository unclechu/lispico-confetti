rec {
  commit = "33ba3457fd86ac04486c2d089adbe98c1bcfbdbd";
  hash = "sha256:004xj3i87l50m43ifm60vyr9d2mpq3jh8c3lsc4s903x7iqfwhpf";
  url = "https://github.com/unclechu/lispico/archive/${commit}.tar.gz";
  pin = builtins.fetchTarball { inherit url; sha256 = hash; };
}
