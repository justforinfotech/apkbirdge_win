package org.owned.board;
import android.app.Activity;
import android.os.Bundle;
import android.widget.Button;
import android.widget.TextView;
public final class BoardActivity extends Activity {
 @Override protected void onCreate(Bundle state){
  super.onCreate(state);
  setContentView(R.layout.board);
  TextView status=findViewById(R.id.notice);
  Button action=findViewById(R.id.publish);
  action.setOnClickListener(v -> status.setText(R.string.published));
 }
}
