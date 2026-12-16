rec {
  commit = "14df077225b77ec4a35d2ffd7a390de8e4b5d1cc";
  hash = "sha256:08zpljpxirf1mcmbasnr2xwyfhvg8sjwcm5gblbd1djkrrpkzcqs";
  url = "https://github.com/unclechu/lispico/archive/${commit}.tar.gz";
  pin = builtins.fetchTarball { inherit url; sha256 = hash; };
}
