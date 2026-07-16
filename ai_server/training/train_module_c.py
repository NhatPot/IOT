"""Train only Module C: soil moisture after 60 minutes."""

try:
    from .train_all import ensure_dirs, make_ds2_features, train_linear_module
except ImportError:  # Allow direct execution from the repository root.
    from train_all import ensure_dirs, make_ds2_features, train_linear_module


if __name__ == "__main__":
    ensure_dirs()
    features = make_ds2_features()
    train_linear_module(
        features,
        "soil_after_60m",
        "model_c_linear_60m.joblib",
        "C",
    )
    print("Module C training complete")

