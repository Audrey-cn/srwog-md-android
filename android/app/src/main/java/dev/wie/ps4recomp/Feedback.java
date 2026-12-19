package dev.wie.ps4recomp;

import android.app.AlertDialog;
import android.content.*;
import android.net.Uri;
import android.os.Build;
import android.text.InputFilter;
import android.widget.*;

final class Feedback {
    private static final String ISSUES = "https://github.com/TrombeCryB/srwog-md-android/issues/new";
    static void open(android.app.Activity a, String report) {
        LinearLayout layout = new LinearLayout(a);
        layout.setOrientation(LinearLayout.VERTICAL);
        int pad = (int)(18 * a.getResources().getDisplayMetrics().density);
        layout.setPadding(pad, 0, pad, 0);
        TextView notice = new TextView(new android.view.ContextThemeWrapper(a, android.R.style.Theme_Material_Dialog_Alert));
        notice.setText("请描述发生在哪一步、能否复现。下方内容可编辑。打开 GitHub 会将内容传给网站，登录并提交后公开可见。请勿填写个人信息。");
        notice.setTextSize(14);
        layout.addView(notice);
        EditText text = new EditText(notice.getContext());
        text.setTextSize(14);
        text.setFilters(new InputFilter[]{new InputFilter.LengthFilter(1800)});
        text.setText("问题描述：\n复现步骤：\n\n" + report);
        text.setSelection(5);
        text.setMinLines(4);
        text.setMaxLines(9);
        layout.addView(text);
        ScrollView scroll = new ScrollView(a);
        scroll.addView(layout);
        AlertDialog dialog = new AlertDialog.Builder(a, android.R.style.Theme_Material_Dialog_Alert).setTitle("反馈问题 · 发送前预览")
                .setView(scroll).setPositiveButton("打开 GitHub", null)
                .setNeutralButton("复制", null).setNegativeButton("分享", null).create();
        dialog.show();
        dialog.getButton(AlertDialog.BUTTON_NEUTRAL).setOnClickListener(v -> copy(a, text.getText().toString()));
        dialog.getButton(AlertDialog.BUTTON_NEGATIVE).setOnClickListener(v -> {
            Intent send = new Intent(Intent.ACTION_SEND).setType("text/plain")
                    .putExtra(Intent.EXTRA_TEXT, text.getText().toString());
            try { a.startActivity(Intent.createChooser(send, "选择接收方")); }
            catch (ActivityNotFoundException missing) { copy(a, text.getText().toString()); }
        });
        dialog.getButton(AlertDialog.BUTTON_POSITIVE).setOnClickListener(v -> {
            String body = text.getText().toString();
            Uri url = Uri.parse(ISSUES).buildUpon().appendQueryParameter("title", "[Android] 启动或游戏问题")
                    .appendQueryParameter("body", body).build();
            if (url.toString().length() > 7500) {
                copy(a, body);
                Toast.makeText(a, "内容较长，请在 GitHub 页面粘贴", Toast.LENGTH_LONG).show();
                url = Uri.parse(ISSUES);
            }
            try { a.startActivity(new Intent(Intent.ACTION_VIEW, url)); }
            catch (ActivityNotFoundException missing) { copy(a, body); }
        });
    }

    private static void copy(Context c, String body) {
        c.getSystemService(ClipboardManager.class).setPrimaryClip(ClipData.newPlainText("月之民", body));
        if (Build.VERSION.SDK_INT < 33) Toast.makeText(c, "报告已复制", Toast.LENGTH_SHORT).show();
    }
}
