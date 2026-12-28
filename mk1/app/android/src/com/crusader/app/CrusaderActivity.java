package com.crusader.app;

import android.os.Bundle;
import android.view.WindowManager;

import org.qtproject.qt.android.bindings.QtActivity;

// FLAG_SECURE impide capturas y grabaciones de pantalla, y deja en blanco la
// miniatura de la app en "recientes".
public class CrusaderActivity extends QtActivity {
    @Override
    public void onCreate(Bundle savedInstanceState) {
        getWindow().addFlags(WindowManager.LayoutParams.FLAG_SECURE);
        super.onCreate(savedInstanceState);
    }
}
