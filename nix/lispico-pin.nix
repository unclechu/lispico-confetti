rec {
  commit = "8e1e7abaa49341fb1c1634fda4d31a7419980269";
  hash = "sha256:0wj75kzbmcxw77k648v9jld1yq9bbdkb7igwnqw7m0bmwbdpy5s9";
  url = "https://github.com/unclechu/lispico/archive/${commit}.tar.gz";
  pin = builtins.fetchTarball { inherit url; sha256 = hash; };
}
